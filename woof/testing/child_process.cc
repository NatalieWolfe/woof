#include "woof/testing/child_process.h"

#include <cerrno>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace woof::testing {

std::uint16_t
parse_listening_port(std::string_view line, std::string_view address) {
  const std::string marker =
      "woof::server listening on " + std::string(address) + ":";
  const std::size_t pos = line.find(marker);
  if (pos == std::string_view::npos) return 0;

  const std::string_view port_str = line.substr(pos + marker.size());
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

child_process::child_process(const std::vector<std::string>& args) {
  if (args.empty() || args[0].empty()) {
    throw std::invalid_argument(
        "child_process requires a non-empty executable path.");
  }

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

child_process::~child_process() {
  if (_pid > 0) {
    (void)::kill(_pid, SIGKILL);
    (void)wait_exit();
  }
  if (_read_fd >= 0) {
    ::close(_read_fd);
    _read_fd = -1;
  }
}

bool child_process::read_line(std::string& out) const {
  out.clear();
  char ch = '\0';
  while (true) {
    const ssize_t n = ::read(_read_fd, &ch, 1);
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

std::uint16_t child_process::wait_for_listening_port(
    std::string_view address, std::string* captured_logs) const {
  std::string line;
  while (read_line(line)) {
    if (captured_logs != nullptr) { captured_logs->append(line); }
    const std::uint16_t port = parse_listening_port(line, address);
    if (port != 0) return port;
  }
  return 0;
}

void child_process::send_signal(int sig) const {
  if (_pid > 0) { (void)::kill(_pid, sig); }
}

int child_process::wait_exit() {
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

std::string child_process::drain_output() const {
  std::string output;
  char buf[512];
  while (true) {
    const ssize_t n = ::read(_read_fd, buf, sizeof(buf));
    if (n > 0) {
      output.append(buf, static_cast<std::size_t>(n));
      continue;
    }
    if (n < 0 && errno == EINTR) continue;
    break;
  }
  return output;
}

} // namespace woof::testing
