#include "woof/service/server.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <fcntl.h>
#include <memory>
#include <mutex>
#include <optional>
#include <poll.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_set>
#include <utility>
#include <vector>

#include <unistd.h>

#include "absl/log/log.h"
#include "grpcpp/grpcpp.h"

#include "woof/co/event_engine_scheduler.h"
#include "woof/co/sync_wait.h"
#include "woof/context/context_container.h"
#include "woof/context/context_registry.h"
#include "woof/flags/flags.h"
#include "woof/flags/parser.h"
#include "woof/service/credentials_provider.h"
#include "woof/service/grpc_bridge.h"
#include "woof/service/handler.h"
#include "woof/service/rpc_observer.h"

namespace woof {
namespace {

flag_registry<
    std::string,
    "listen_address",
    "0.0.0.0",
    "Address on which woof::server listens.">
    _listen_address_flag;

flag_registry<
    std::uint16_t,
    "port",
    50051,
    "TCP port on which woof::server listens (0 for ephemeral).">
    _port_flag;

static_assert(std::atomic<int>::is_always_lock_free);
std::atomic<int> signal_write_fd{-1};

// Async-signal-safe handler waking server::run() via a non-blocking pipe.
void _handle_termination_signal(int /*signal_number*/) {
  const int write_fd = signal_write_fd.load(std::memory_order_acquire);
  if (write_fd >= 0) {
    const char byte = 1;
    (void)::write(write_fd, &byte, 1);
  }
}

// Creates a non-blocking close-on-exec POSIX pipe pair.
void _create_nonblocking_pipe(int fds[2]) {
  if (::pipe(fds) != 0) {
    throw std::runtime_error("Failed to create pipe for server lifecycle.");
  }
  for (int i = 0; i < 2; ++i) {
    const int flags = ::fcntl(fds[i], F_GETFL, 0);
    if (flags >= 0) { (void)::fcntl(fds[i], F_SETFL, flags | O_NONBLOCK); }
    const int fd_flags = ::fcntl(fds[i], F_GETFD, 0);
    if (fd_flags >= 0) {
      (void)::fcntl(fds[i], F_SETFD, fd_flags | FD_CLOEXEC);
    }
  }
}

// Closes a pipe fd if open and resets it to -1.
void _close_fd(int& fd) noexcept {
  if (fd >= 0) {
    ::close(fd);
    fd = -1;
  }
}

} // namespace

struct server::_impl {
  server_options options;
  mutable std::mutex mutex;
  std::condition_variable shutdown_cv;
  std::condition_variable run_waiters_cv;

  bool started = false;
  bool shutting_down = false;
  bool shutdown_complete = false;
  int active_run_waiters = 0;
  std::uint16_t bound_port = 0;

  std::vector<std::string> attached_services;
  std::unordered_set<std::string> attached_service_set;

  std::unique_ptr<context_container> server_contexts;
  std::vector<std::shared_ptr<void>> grpc_services;
  std::unique_ptr<grpc::Server> grpc_server;

  int shutdown_pipe_fds[2] = {-1, -1};
  int signal_pipe_fds[2] = {-1, -1};
  bool signal_handlers_installed = false;
  struct sigaction prev_sigint{};
  struct sigaction prev_sigterm{};

  // Restores prior signal handlers and closes lifecycle pipes.
  void cleanup_pipes_and_signals() noexcept {
    if (signal_handlers_installed) {
      signal_write_fd.store(-1, std::memory_order_release);
      (void)::sigaction(SIGINT, &prev_sigint, nullptr);
      (void)::sigaction(SIGTERM, &prev_sigterm, nullptr);
      signal_handlers_installed = false;
    }
    _close_fd(signal_pipe_fds[0]);
    _close_fd(signal_pipe_fds[1]);
    _close_fd(shutdown_pipe_fds[0]);
    _close_fd(shutdown_pipe_fds[1]);
  }
};

server::server(server_options options) : _impl_ptr(std::make_unique<_impl>()) {
  _impl_ptr->options = std::move(options);
}

server::~server() {
  shutdown();
}

void server::attach_service_by_name(std::string_view service_name) {
  if (service_name.empty()) {
    throw std::invalid_argument("Service name must not be empty.");
  }
  std::lock_guard<std::mutex> lock(_impl_ptr->mutex);
  if (_impl_ptr->started) {
    throw std::logic_error("Cannot attach services after server::start().");
  }
  const std::string key(service_name);
  if (_impl_ptr->attached_service_set.insert(key).second) {
    _impl_ptr->attached_services.push_back(key);
  }
}

void server::start() {
  apply_config_flags();

  std::vector<std::string> services_to_start;
  co::scheduler* sched_ptr = nullptr;
  std::string listen_address;
  std::uint16_t requested_port = 0;

  {
    std::lock_guard<std::mutex> lock(_impl_ptr->mutex);
    if (_impl_ptr->started) {
      throw std::logic_error("server::start() has already been called.");
    }
    if (_impl_ptr->shutting_down || _impl_ptr->shutdown_complete) {
      throw std::logic_error("Cannot start a server after shutdown().");
    }
    services_to_start = _impl_ptr->attached_services;
    sched_ptr = _impl_ptr->options.scheduler != nullptr
        ? _impl_ptr->options.scheduler
        : &co::default_scheduler();
    listen_address = _impl_ptr->options.listen_address.empty()
        ? _listen_address_flag()
        : _impl_ptr->options.listen_address;
    requested_port = _impl_ptr->options.port.has_value()
        ? *_impl_ptr->options.port
        : _port_flag();
  }

  // Verify every attached service and every RPC method has a handler.
  std::vector<service_internal::service_descriptor> service_descriptors;
  service_descriptors.reserve(services_to_start.size());
  std::vector<context_dependency> root_deps;
  std::unordered_set<std::type_index> seen_deps;

  auto add_root_dep = [&](const context_dependency& dep) {
    if (seen_deps.insert(dep.type).second) { root_deps.push_back(dep); }
  };

  for (const std::string& service_name : services_to_start) {
    const std::optional<service_internal::service_descriptor> svc_desc =
        service_internal::find_service_descriptor(service_name);
    if (!svc_desc.has_value()) {
      throw std::runtime_error(
          "Attached service is not registered: " + service_name);
    }
    if (!svc_desc->grpc_service_factory) {
      throw std::runtime_error(
          "Attached service has no gRPC CallbackService factory: " +
          service_name);
    }

    for (const std::string& method_name : svc_desc->method_names) {
      const std::optional<service_internal::handler_descriptor> handler_desc =
          service_internal::find_handler_descriptor(service_name, method_name);
      if (!handler_desc.has_value()) {
        throw std::runtime_error(
            "Missing registered woof::handler for RPC method: " + service_name +
            "/" + method_name);
      }
      for (const context_dependency& dep : handler_desc->dependencies) {
        add_root_dep(dep);
      }
    }

    service_descriptors.push_back(*svc_desc);
  }

  const bool has_credentials_provider =
      context_internal::has_context_descriptor(
          std::type_index(typeid(credentials_provider)));
  if (has_credentials_provider) {
    add_root_dep(make_context_dependency<credentials_provider>());
  }

  const bool has_rpc_observer = context_internal::has_context_descriptor(
      std::type_index(typeid(rpc_observer)));
  if (has_rpc_observer) {
    add_root_dep(make_context_dependency<rpc_observer>());
  }

  // Validate full DAG and eagerly initialize server_contexts before bind.
  auto container = std::make_unique<context_container>();
  container->validate(root_deps);
  co::sync_wait(
      container->init_server_contexts(root_deps, *sched_ptr), *sched_ptr);

  const insecure_credentials_provider default_credentials;
  const credentials_provider& creds_provider = has_credentials_provider
      ? container->get<credentials_provider>()
      : static_cast<const credentials_provider&>(default_credentials);
  rpc_observer* observer_ptr =
      has_rpc_observer ? &container->get<rpc_observer>() : nullptr;

  std::shared_ptr<grpc::ServerCredentials> server_creds =
      service_internal::make_grpc_server_credentials(
          creds_provider.server_credentials());

  const service_internal::service_runtime_context runtime_ctx{
      .server_contexts = container.get(),
      .scheduler = sched_ptr,
      .observer = observer_ptr,
  };

  std::vector<std::shared_ptr<void>> instantiated_services;
  instantiated_services.reserve(service_descriptors.size());

  grpc::ServerBuilder builder;
  int selected_port = 0;
  const std::string bind_address =
      listen_address + ":" + std::to_string(requested_port);
  builder.AddListeningPort(
      bind_address, std::move(server_creds), &selected_port);

  for (const service_internal::service_descriptor& svc_desc :
       service_descriptors) {
    std::shared_ptr<void> svc_ptr = svc_desc.grpc_service_factory(runtime_ctx);
    if (!svc_ptr) {
      throw std::runtime_error(
          "Service factory returned nullptr for: " + svc_desc.service_name);
    }
    builder.RegisterService(static_cast<grpc::Service*>(svc_ptr.get()));
    instantiated_services.push_back(std::move(svc_ptr));
  }

  std::unique_ptr<grpc::Server> grpc_server = builder.BuildAndStart();
  if (!grpc_server || selected_port <= 0) {
    throw std::runtime_error("Failed to bind gRPC server on " + bind_address);
  }

  std::lock_guard<std::mutex> lock(_impl_ptr->mutex);
  _create_nonblocking_pipe(_impl_ptr->shutdown_pipe_fds);
  if (_impl_ptr->options.install_signal_handlers) {
    _create_nonblocking_pipe(_impl_ptr->signal_pipe_fds);
    signal_write_fd.store(
        _impl_ptr->signal_pipe_fds[1], std::memory_order_release);

    struct sigaction sa{};
    sa.sa_handler = &_handle_termination_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    (void)::sigaction(SIGINT, &sa, &_impl_ptr->prev_sigint);
    (void)::sigaction(SIGTERM, &sa, &_impl_ptr->prev_sigterm);
    _impl_ptr->signal_handlers_installed = true;
  }

  _impl_ptr->server_contexts = std::move(container);
  _impl_ptr->grpc_services = std::move(instantiated_services);
  _impl_ptr->grpc_server = std::move(grpc_server);
  _impl_ptr->bound_port = static_cast<std::uint16_t>(selected_port);
  _impl_ptr->started = true;

  LOG(INFO) << "woof::server listening on " << listen_address << ":"
            << _impl_ptr->bound_port;
}

void server::run() {
  int shutdown_read_fd = -1;
  int signal_read_fd = -1;
  {
    std::lock_guard<std::mutex> lock(_impl_ptr->mutex);
    if (_impl_ptr->shutting_down || _impl_ptr->shutdown_complete) { return; }
    if (!_impl_ptr->started) {
      throw std::logic_error("server::run() called before server::start().");
    }
    shutdown_read_fd = _impl_ptr->shutdown_pipe_fds[0];
    signal_read_fd = _impl_ptr->signal_pipe_fds[0];
    ++_impl_ptr->active_run_waiters;
  }

  {
    struct _waiter_guard {
      _impl* impl;
      ~_waiter_guard() {
        std::lock_guard<std::mutex> lock(impl->mutex);
        if (--impl->active_run_waiters == 0) {
          impl->run_waiters_cv.notify_all();
        }
      }
    } guard{_impl_ptr.get()};

    std::vector<struct pollfd> fds;
    if (shutdown_read_fd >= 0) {
      fds.push_back(pollfd{.fd = shutdown_read_fd, .events = POLLIN});
    }
    if (signal_read_fd >= 0) {
      fds.push_back(pollfd{.fd = signal_read_fd, .events = POLLIN});
    }

    while (!fds.empty()) {
      const int ready = ::poll(fds.data(), static_cast<nfds_t>(fds.size()), -1);
      if (ready < 0) {
        if (errno == EINTR) { continue; }
        break;
      }
      bool triggered = false;
      for (const struct pollfd& pfd : fds) {
        if ((pfd.revents & (POLLIN | POLLHUP | POLLERR | POLLNVAL)) != 0) {
          triggered = true;
          break;
        }
      }
      if (triggered) { break; }
    }
  }

  shutdown();
}

void server::shutdown() {
  std::unique_ptr<grpc::Server> grpc_server;
  std::vector<std::shared_ptr<void>> grpc_services;
  std::unique_ptr<context_container> server_contexts;
  std::chrono::nanoseconds grace_period{0};

  {
    std::unique_lock<std::mutex> lock(_impl_ptr->mutex);
    if (!_impl_ptr->started || _impl_ptr->shutdown_complete) { return; }
    if (_impl_ptr->shutting_down) {
      _impl_ptr->shutdown_cv.wait(
          lock, [this] { return _impl_ptr->shutdown_complete; });
      return;
    }
    _impl_ptr->shutting_down = true;
    if (_impl_ptr->shutdown_pipe_fds[1] >= 0) {
      const char byte = 1;
      (void)::write(_impl_ptr->shutdown_pipe_fds[1], &byte, 1);
    }
    grace_period = _impl_ptr->options.shutdown_grace_period;
    grpc_server = std::move(_impl_ptr->grpc_server);
    grpc_services = std::move(_impl_ptr->grpc_services);
    server_contexts = std::move(_impl_ptr->server_contexts);
    _impl_ptr->bound_port = 0;
  }

  if (grpc_server) {
    const auto deadline = std::chrono::system_clock::now() +
        std::chrono::duration_cast<std::chrono::system_clock::duration>(
                              grace_period);
    grpc_server->Shutdown(deadline);
    grpc_server->Wait();
    grpc_server.reset();
  }
  grpc_services.clear();

  // Destroy server_contexts in strict reverse dependency order after RPCs
  // drain.
  server_contexts.reset();

  {
    std::unique_lock<std::mutex> lock(_impl_ptr->mutex);
    _impl_ptr->run_waiters_cv.wait(
        lock, [this] { return _impl_ptr->active_run_waiters == 0; });
    _impl_ptr->cleanup_pipes_and_signals();
    _impl_ptr->started = false;
    _impl_ptr->shutting_down = false;
    _impl_ptr->shutdown_complete = true;
  }
  _impl_ptr->shutdown_cv.notify_all();

  LOG(INFO) << "woof::server shut down cleanly.";
}

std::uint16_t server::bound_port() const noexcept {
  std::lock_guard<std::mutex> lock(_impl_ptr->mutex);
  return _impl_ptr->bound_port;
}

const context_container& server::server_contexts() const {
  std::lock_guard<std::mutex> lock(_impl_ptr->mutex);
  if (!_impl_ptr->server_contexts) {
    throw std::logic_error("Server contexts are not initialized.");
  }
  return *_impl_ptr->server_contexts;
}

} // namespace woof
