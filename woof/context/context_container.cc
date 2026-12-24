#include "woof/context/context_container.h"

#include <algorithm>
#include <coroutine>
#include <cstddef>
#include <exception>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace woof {

namespace {

enum class _visit_state {
  UNVISITED = 0,
  VISITING = 1,
  VISITED = 2,
};

struct _dag_node {
  context_internal::context_descriptor descriptor;
  std::size_t in_degree = 0;
  std::vector<std::size_t> dependents;
};

struct _dag_execution_state {
  std::mutex mutex;
  std::unordered_map<std::type_index, void*>* live_ptrs = nullptr;
  std::vector<std::pair<
      std::type_index,
      std::pair<context_scope, context_internal::erased_context_ptr>>>
      created;
  co::scheduler* sched = nullptr;
  std::coroutine_handle<> continuation = std::noop_coroutine();
  std::vector<_dag_node> nodes;
  std::size_t in_flight = 0;
  bool failed = false;
  std::exception_ptr first_exception = nullptr;
};

// Self-destroying coroutine running one DAG node and waking newly ready nodes.
struct _dag_task {
  struct promise_type {
    co::scheduler* current_scheduler = nullptr;
    _dag_execution_state* state = nullptr;

    _dag_task get_return_object() noexcept {
      return _dag_task{
          std::coroutine_handle<promise_type>::from_promise(*this)};
    }

    std::suspend_always initial_suspend() const noexcept { return {}; }

    struct _final_awaiter {
      bool await_ready() const noexcept { return false; }

      std::coroutine_handle<>
      await_suspend(std::coroutine_handle<promise_type> self) const noexcept {
        _dag_execution_state* exec = self.promise().state;
        std::coroutine_handle<> next = std::noop_coroutine();
        if (exec != nullptr) {
          std::lock_guard<std::mutex> lock(exec->mutex);
          --exec->in_flight;
          if (exec->in_flight == 0) { next = exec->continuation; }
        }
        self.destroy();
        return next;
      }

      void await_resume() const noexcept {}
    };

    _final_awaiter final_suspend() const noexcept { return {}; }
    void return_void() noexcept {}
    void unhandled_exception() noexcept { std::terminate(); }
  };

  std::coroutine_handle<promise_type> handle;
};

// Builds a dependency map for node from live_ptrs under state.mutex.
context_internal::dependency_map _snapshot_dependencies(
    _dag_execution_state& state,
    const context_internal::context_descriptor& descriptor) {
  context_internal::dependency_map deps;
  std::lock_guard<std::mutex> lock(state.mutex);
  for (const context_dependency& dep : descriptor.dependencies) {
    auto itr = state.live_ptrs->find(dep.type);
    if (itr == state.live_ptrs->end()) {
      throw std::runtime_error(
          "Missing dependency during context initialization: " +
          context_internal::readable_type_name(dep.type));
    }
    deps.emplace(dep.type, itr->second);
  }
  return deps;
}

_dag_task _run_dag_node(_dag_execution_state& state, std::size_t node_index) {
  std::vector<_dag_task> ready_tasks;
  try {
    const context_internal::context_descriptor& descriptor =
        state.nodes[node_index].descriptor;
    context_internal::dependency_map factory_deps =
        _snapshot_dependencies(state, descriptor);
    context_internal::dependency_map bind_deps = factory_deps;

    context_internal::erased_context_ptr instance =
        co_await descriptor.factory(std::move(factory_deps));

    if (descriptor.bind_dependencies_fn != nullptr) {
      descriptor.bind_dependencies_fn(instance.get(), std::move(bind_deps));
    }

    std::lock_guard<std::mutex> lock(state.mutex);
    void* raw_ptr = instance.get();
    state.live_ptrs->emplace(descriptor.type, raw_ptr);
    state.created.emplace_back(
        descriptor.type, std::make_pair(descriptor.scope, std::move(instance)));

    if (!state.failed) {
      std::vector<std::size_t> ready_indices;
      for (std::size_t dep_idx : state.nodes[node_index].dependents) {
        if (--state.nodes[dep_idx].in_degree == 0) {
          ready_indices.push_back(dep_idx);
        }
      }
      ready_tasks.reserve(ready_indices.size());
      for (std::size_t ready_idx : ready_indices) {
        _dag_task task = _run_dag_node(state, ready_idx);
        task.handle.promise().current_scheduler = state.sched;
        task.handle.promise().state = &state;
        ready_tasks.push_back(task);
      }
      state.in_flight += ready_tasks.size();
    }
  } catch (...) {
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.first_exception == nullptr) {
      state.first_exception = std::current_exception();
    }
    state.failed = true;
  }

  for (_dag_task& task : ready_tasks) { state.sched->schedule(task.handle); }
}

struct _dag_run_awaiter {
  _dag_execution_state& state;
  std::vector<std::size_t> initial_ready;

  bool await_ready() const noexcept { return initial_ready.empty(); }

  bool await_suspend(std::coroutine_handle<> parent) {
    std::vector<_dag_task> tasks;
    tasks.reserve(initial_ready.size());
    {
      std::lock_guard<std::mutex> lock(state.mutex);
      state.continuation = parent;
      for (std::size_t idx : initial_ready) {
        _dag_task task = _run_dag_node(state, idx);
        task.handle.promise().current_scheduler = state.sched;
        task.handle.promise().state = &state;
        tasks.push_back(task);
      }
      state.in_flight = tasks.size() + 1;
    }

    for (_dag_task& task : tasks) { state.sched->schedule(task.handle); }

    std::lock_guard<std::mutex> lock(state.mutex);
    --state.in_flight;
    return state.in_flight != 0;
  }

  void await_resume() const noexcept {}
};

// Formats a readable DFS cycle string ending back at repeated_type.
std::string _format_cycle(
    const std::vector<std::type_index>& path, std::type_index repeated_type) {
  auto itr = std::find(path.begin(), path.end(), repeated_type);
  std::string message = "Context dependency cycle detected: ";
  for (auto cur = itr; cur != path.end(); ++cur) {
    if (cur != itr) { message += " -> "; }
    message += context_internal::readable_type_name(*cur);
  }
  message += " -> " + context_internal::readable_type_name(repeated_type);
  return message;
}

} // namespace

context_container::~context_container() {
  _destroy_instances_from(0);
}

std::unique_ptr<context_container> context_container::create_child() const {
  return std::make_unique<context_container>(_child_tag{}, this);
}

void context_container::_store_override_instance(
    std::type_index type,
    context_scope scope,
    context_internal::erased_context_ptr instance) {
  auto itr = _instances.find(type);
  if (itr != _instances.end()) {
    std::erase(_destruction_order, type);
    itr->second = _instance_entry{scope, std::move(instance)};
  } else {
    _instances.emplace(type, _instance_entry{scope, std::move(instance)});
  }
  _destruction_order.push_back(type);
}

void context_container::_store_override_factory(
    context_internal::context_descriptor desc) {
  _factory_overrides.insert_or_assign(desc.type, std::move(desc));
}

std::optional<context_internal::context_descriptor>
context_container::_find_descriptor(std::type_index type) const {
  auto itr = _factory_overrides.find(type);
  if (itr != _factory_overrides.end()) { return itr->second; }
  if (_parent != nullptr) { return _parent->_find_descriptor(type); }
  return context_internal::find_context_descriptor(type);
}

const context_container::_instance_entry*
context_container::_find_instance_entry(std::type_index type) const noexcept {
  auto itr = _instances.find(type);
  if (itr != _instances.end()) { return &itr->second; }
  if (_parent != nullptr) { return _parent->_find_instance_entry(type); }
  return nullptr;
}

void* context_container::_require_instance(std::type_index type) const {
  const _instance_entry* entry = _find_instance_entry(type);
  if (entry == nullptr) {
    throw std::runtime_error(
        "Context is not initialized in container: " +
        context_internal::readable_type_name(type));
  }
  return entry->instance.get();
}

void context_container::_destroy_instances_from(
    std::size_t start_index) noexcept {
  while (_destruction_order.size() > start_index) {
    std::type_index type = _destruction_order.back();
    _destruction_order.pop_back();
    _instances.erase(type);
  }
}

void context_container::validate(
    std::span<const context_dependency> roots) const {
  std::unordered_map<std::type_index, _visit_state> states;
  std::vector<std::type_index> path;

  auto dfs = [&](auto& self,
                 const context_dependency& node,
                 std::optional<std::type_index> required_by,
                 std::optional<context_scope> parent_scope) -> void {
    if (parent_scope.has_value() && *parent_scope == context_scope::SERVER &&
        node.scope == context_scope::REQUEST) {
      throw std::runtime_error(
          "Scope violation: server_context " +
          context_internal::readable_type_name(*required_by) +
          " cannot depend on request_context " +
          context_internal::readable_type_name(node.type));
    }

    _visit_state state = states[node.type];
    if (state == _visit_state::VISITING) {
      throw std::runtime_error(_format_cycle(path, node.type));
    }
    if (state == _visit_state::VISITED) { return; }

    if (const _instance_entry* existing = _find_instance_entry(node.type);
        existing != nullptr) {
      if (parent_scope.has_value() && *parent_scope == context_scope::SERVER &&
          existing->scope == context_scope::REQUEST) {
        throw std::runtime_error(
            "Scope violation: server_context " +
            context_internal::readable_type_name(*required_by) +
            " cannot depend on request_context " +
            context_internal::readable_type_name(node.type));
      }
      states[node.type] = _visit_state::VISITED;
      return;
    }

    std::optional<context_internal::context_descriptor> desc =
        _find_descriptor(node.type);
    if (!desc.has_value()) {
      std::string message = "Missing context factory registration for: " +
          context_internal::readable_type_name(node.type);
      if (required_by.has_value()) {
        message += " (required by " +
            context_internal::readable_type_name(*required_by) + ")";
      }
      throw std::runtime_error(std::move(message));
    }

    if (parent_scope.has_value() && *parent_scope == context_scope::SERVER &&
        desc->scope == context_scope::REQUEST) {
      throw std::runtime_error(
          "Scope violation: server_context " +
          context_internal::readable_type_name(*required_by) +
          " cannot depend on request_context " +
          context_internal::readable_type_name(node.type));
    }
    if (desc->scope != node.scope) {
      throw std::runtime_error(
          "Context scope mismatch for: " +
          context_internal::readable_type_name(node.type));
    }

    states[node.type] = _visit_state::VISITING;
    path.push_back(node.type);
    for (const context_dependency& dep : desc->dependencies) {
      self(self, dep, node.type, desc->scope);
    }
    path.pop_back();
    states[node.type] = _visit_state::VISITED;
  };

  for (const context_dependency& root : roots) {
    dfs(dfs, root, std::nullopt, std::nullopt);
  }
}

future<void> context_container::init_server_contexts(
    std::span<const context_dependency> roots, co::scheduler& sched) {
  return _init_server_contexts_impl(
      std::vector<context_dependency>(roots.begin(), roots.end()), sched);
}

future<void> context_container::init_request_contexts(
    std::span<const context_dependency> roots, co::scheduler& sched) {
  return _init_request_contexts_impl(
      std::vector<context_dependency>(roots.begin(), roots.end()), sched);
}

future<void> context_container::_init_server_contexts_impl(
    std::vector<context_dependency> roots, co::scheduler& sched) {
  if (_parent != nullptr) {
    throw std::logic_error(
        "init_server_contexts cannot be called on a child container.");
  }
  co_await _execute_dag(std::move(roots), context_scope::SERVER, sched);
}

future<void> context_container::_init_request_contexts_impl(
    std::vector<context_dependency> roots, co::scheduler& sched) {
  co_await _execute_dag(std::move(roots), context_scope::REQUEST, sched);
}

future<void> context_container::_execute_dag(
    std::vector<context_dependency> roots,
    context_scope target_scope,
    co::scheduler& sched) {
  validate(roots);

  std::unordered_map<std::type_index, std::size_t> node_indices;
  std::unordered_set<std::type_index> visited;
  std::vector<_dag_node> nodes;

  auto collect = [&](auto& self, const context_dependency& node) -> void {
    if (!visited.insert(node.type).second) { return; }
    if (_find_instance_entry(node.type) != nullptr) { return; }

    if (target_scope == context_scope::REQUEST &&
        node.scope == context_scope::SERVER) {
      throw std::runtime_error(
          "Server context is not initialized in parent container: " +
          context_internal::readable_type_name(node.type));
    }

    std::optional<context_internal::context_descriptor> desc =
        _find_descriptor(node.type);
    if (!desc.has_value()) { return; }

    for (const context_dependency& dep : desc->dependencies) {
      self(self, dep);
    }

    if (desc->scope == target_scope) {
      std::size_t idx = nodes.size();
      node_indices.emplace(desc->type, idx);
      nodes.push_back(_dag_node{.descriptor = std::move(*desc)});
    }
  };

  for (const context_dependency& root : roots) { collect(collect, root); }
  if (nodes.empty()) { co_return; }

  for (std::size_t idx = 0; idx < nodes.size(); ++idx) {
    for (const context_dependency& dep : nodes[idx].descriptor.dependencies) {
      auto dep_itr = node_indices.find(dep.type);
      if (dep_itr != node_indices.end()) {
        ++nodes[idx].in_degree;
        nodes[dep_itr->second].dependents.push_back(idx);
      }
    }
  }

  std::vector<std::size_t> initial_ready;
  for (std::size_t idx = 0; idx < nodes.size(); ++idx) {
    if (nodes[idx].in_degree == 0) { initial_ready.push_back(idx); }
  }

  std::unordered_map<std::type_index, void*> live_ptrs;
  auto populate_ptrs = [&](auto& self,
                           const context_container* current) -> void {
    if (current == nullptr) { return; }
    self(self, current->_parent);
    for (const auto& [type, entry] : current->_instances) {
      live_ptrs.insert_or_assign(type, entry.instance.get());
    }
  };
  populate_ptrs(populate_ptrs, this);

  _dag_execution_state state;
  state.live_ptrs = &live_ptrs;
  state.sched = &sched;
  state.nodes = std::move(nodes);

  co_await _dag_run_awaiter{state, std::move(initial_ready)};

  const std::size_t batch_start = _destruction_order.size();
  for (auto& [type, entry_pair] : state.created) {
    _instances.emplace(
        type, _instance_entry{entry_pair.first, std::move(entry_pair.second)});
    _destruction_order.push_back(type);
  }

  if (state.first_exception != nullptr) {
    _destroy_instances_from(batch_start);
    std::rethrow_exception(state.first_exception);
  }
}

} // namespace woof
