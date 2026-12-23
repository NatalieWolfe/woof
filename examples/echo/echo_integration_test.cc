#include <cerrno>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "examples/echo/proto/example_service.pb.h"
#include "examples/echo/proto/example_service.woof.h"
#include "woof/co/event_engine_scheduler.h"
#include "woof/co/future.h"
#include "woof/co/sync_wait.h"
#include "woof/co/when_all.h"
#include "woof/context/context_container.h"
#include "woof/context/context_registry.h"
#include "woof/errors/status.h"
#include "woof/flags/flags.h"

#if __has_include(<grpcpp/grpcpp.h>)
constexpr bool HAS_GRPCPP_HEADER = true;
#else
constexpr bool HAS_GRPCPP_HEADER = false;
#endif
static_assert(
    !HAS_GRPCPP_HEADER,
    "Client integration code must not transitively see <grpcpp/grpcpp.h>.");

namespace woof::example {
namespace {

std::string _g_server_binary_path;

// Reads a single line from fd (including trailing newline if present).
bool _read_line(int fd, std::string& out) {
  out.clear();
  char ch = '\0';
  while (true) {
    const ssize_t n = ::read(fd, &ch, 1);
    if (n > 0) {
      out.push_back(ch);
      if (ch == '\n') return true;
      continue;
    }
    if (n == 0) return !out.empty();
    if (errno == EINTR) continue;
    return false;
  }
}

// Parses the bound port from a woof::server listening log line.
std::uint16_t _parse_listening_port(std::string_view line) {
  constexpr std::string_view MARKER = "woof::server listening on 127.0.0.1:";
  const std::size_t pos = line.find(MARKER);
  if (pos == std::string_view::npos) return 0;
  const std::string_view port_str = line.substr(pos + MARKER.size());
  unsigned long parsed = 0;
  std::size_t digits = 0;
  while (digits < port_str.size() && port_str[digits] >= '0' &&
         port_str[digits] <= '9') {
    parsed = parsed * 10 + static_cast<unsigned long>(port_str[digits] - '0');
    ++digits;
  }
  if (digits == 0 || parsed == 0 || parsed > 65535) return 0;
  return static_cast<std::uint16_t>(parsed);
}

// RAII child process handle capturing combined stdout/stderr output.
class _child_process {
public:
  explicit _child_process(const std::vector<std::string>& args) {
    int pipe_fds[2] = {-1, -1};
    if (::pipe(pipe_fds) != 0) {
      throw std::runtime_error("Failed to create pipe for child process.");
    }
    const pid_t pid = ::fork();
    if (pid < 0) {
      ::close(pipe_fds[0]);
      ::close(pipe_fds[1]);
      throw std::runtime_error("Failed to fork child process.");
    }
    if (pid == 0) {
      ::close(pipe_fds[0]);
      ::dup2(pipe_fds[1], STDOUT_FILENO);
      ::dup2(pipe_fds[1], STDERR_FILENO);
      ::close(pipe_fds[1]);

      std::vector<char*> argv;
      argv.reserve(args.size() + 1);
      for (const std::string& arg : args) {
        argv.push_back(const_cast<char*>(arg.c_str()));
      }
      argv.push_back(nullptr);
      ::execv(argv[0], argv.data());
      ::_exit(127);
    }
    ::close(pipe_fds[1]);
    _pid = pid;
    _read_fd = pipe_fds[0];
  }

  ~_child_process() {
    if (_pid > 0) {
      (void)::kill(_pid, SIGKILL);
      (void)wait_exit();
    }
    if (_read_fd >= 0) {
      ::close(_read_fd);
      _read_fd = -1;
    }
  }

  int read_fd() const noexcept { return _read_fd; }

  void send_signal(int sig) const {
    if (_pid > 0) { (void)::kill(_pid, sig); }
  }

  int wait_exit() {
    if (_pid <= 0) return -1;
    int status = 0;
    while (::waitpid(_pid, &status, 0) < 0) {
      if (errno != EINTR) break;
    }
    _pid = -1;
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return -1;
  }

  void drain_output() const {
    char buf[512];
    while (true) {
      const ssize_t n = ::read(_read_fd, buf, sizeof(buf));
      if (n > 0) continue;
      if (n < 0 && errno == EINTR) continue;
      break;
    }
  }

private:
  pid_t _pid = -1;
  int _read_fd = -1;
};

TEST(EchoIntegrationTest, ClientInvokesLiveServerOverTcp) {
  ASSERT_FALSE(_g_server_binary_path.empty());

  _child_process server_proc({
      _g_server_binary_path,
      "--listen_address=127.0.0.1",
      "--port=0",
  });

  std::uint16_t port = 0;
  std::string logs;
  std::string line;
  while (_read_line(server_proc.read_fd(), line)) {
    logs.append(line);
    port = _parse_listening_port(line);
    if (port != 0) break;
  }
  ASSERT_NE(port, 0) << "Echo server failed to bind port. Logs:\n" << logs;

  const woof::scoped_flag_override host_override(
      "example_service_host", "127.0.0.1:" + std::to_string(port));

  woof::context_container server_contexts;
  const std::vector<woof::context_dependency> root_deps = {
      woof::make_context_dependency<example_client>(),
  };
  server_contexts.validate(root_deps);
  woof::co::sync_wait(
      server_contexts.init_server_contexts(
          root_deps, woof::co::default_scheduler()),
      woof::co::default_scheduler());

  std::unique_ptr<woof::context_container> request_contexts =
      server_contexts.create_child();
  woof::co::sync_wait(
      request_contexts->init_request_contexts(
          root_deps, woof::co::default_scheduler()),
      woof::co::default_scheduler());

  example_client& client = request_contexts->get<example_client>();

  EchoRequest request;
  request.set_in("hello");
  const EchoResponse response =
      woof::co::sync_wait(client.echo(request), woof::co::default_scheduler());
  EXPECT_EQ(response.out(), "Echo: hello");

  EchoRequest empty_request;
  EXPECT_THROW(
      (void)woof::co::sync_wait(
          client.echo(empty_request), woof::co::default_scheduler()),
      woof::invalid_argument);

  server_proc.send_signal(SIGTERM);
  server_proc.drain_output();
  EXPECT_EQ(server_proc.wait_exit(), 0);
}

TEST(EchoIntegrationTest, BatchDeferredWhenAllWithTemporaryRequests) {
  ASSERT_FALSE(_g_server_binary_path.empty());

  _child_process server_proc({
      _g_server_binary_path,
      "--listen_address=127.0.0.1",
      "--port=0",
  });

  std::uint16_t port = 0;
  std::string logs;
  std::string line;
  while (_read_line(server_proc.read_fd(), line)) {
    logs.append(line);
    port = _parse_listening_port(line);
    if (port != 0) break;
  }
  ASSERT_NE(port, 0) << "Echo server failed to bind port. Logs:\n" << logs;

  const woof::scoped_flag_override host_override(
      "example_service_host", "127.0.0.1:" + std::to_string(port));

  woof::context_container server_contexts;
  const std::vector<woof::context_dependency> root_deps = {
      woof::make_context_dependency<example_client>(),
  };
  server_contexts.validate(root_deps);
  woof::co::sync_wait(
      server_contexts.init_server_contexts(
          root_deps, woof::co::default_scheduler()),
      woof::co::default_scheduler());

  std::unique_ptr<woof::context_container> request_contexts =
      server_contexts.create_child();
  woof::co::sync_wait(
      request_contexts->init_request_contexts(
          root_deps, woof::co::default_scheduler()),
      woof::co::default_scheduler());

  example_client& client = request_contexts->get<example_client>();

  constexpr std::size_t BATCH_SIZE = 8;
  std::vector<woof::future<EchoResponse>> calls;
  calls.reserve(BATCH_SIZE);
  for (std::size_t i = 0; i < BATCH_SIZE; ++i) {
    EchoRequest req;
    req.set_in("item-" + std::to_string(i));
    calls.push_back(client.echo(req));
  }

  const std::vector<EchoResponse> responses = woof::co::sync_wait(
      woof::co::when_all(std::move(calls)), woof::co::default_scheduler());
  ASSERT_EQ(responses.size(), BATCH_SIZE);
  for (std::size_t i = 0; i < BATCH_SIZE; ++i) {
    EXPECT_EQ(responses[i].out(), "Echo: item-" + std::to_string(i));
  }

  server_proc.send_signal(SIGTERM);
  server_proc.drain_output();
  EXPECT_EQ(server_proc.wait_exit(), 0);
}

} // namespace
} // namespace woof::example

int main(int argc, char* argv[]) {
  ::testing::InitGoogleTest(&argc, argv);
  if (argc > 1) { woof::example::_g_server_binary_path = argv[1]; }
  return RUN_ALL_TESTS();
}
