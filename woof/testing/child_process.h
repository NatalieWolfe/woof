#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <sys/types.h>

namespace woof::testing {

/**
 * @brief Parses the bound port from a woof::server listening log line.
 *
 * @param line    Log line emitted by woof::server.
 * @param address Expected bind address prefix (defaults to "127.0.0.1").
 *
 * @return Parsed TCP port in [1, 65535], or 0 if not present or invalid.
 */
[[nodiscard]] std::uint16_t parse_listening_port(
    std::string_view line, std::string_view address = "127.0.0.1");

/**
 * @brief RAII child process handle capturing combined stdout and stderr output.
 *
 * Thread-compatible; external synchronization is required if shared across
 * threads. Sends SIGKILL and reaps the child in the destructor if wait_exit()
 * has not already completed.
 */
class child_process {
public:
  /**
   * @brief Spawns a child process executing args[0] with arguments args.
   *
   * @param args Non-empty argv vector where args[0] is the executable path.
   *
   * @throws std::invalid_argument If args is empty or args[0] is empty.
   * @throws std::runtime_error    If pipe() or fork() fails.
   */
  explicit child_process(const std::vector<std::string>& args);

  /**
   * @brief Force-kills and reaps any still-running child, then closes the pipe.
   */
  ~child_process();

  child_process(const child_process&) = delete;
  child_process& operator=(const child_process&) = delete;
  child_process(child_process&&) = delete;
  child_process& operator=(child_process&&) = delete;

  /**
   * @brief Reads the next line (including trailing newline if present).
   *
   * @param out Populated with the line read from the child's output pipe.
   *
   * @return True if any bytes were read, false on EOF or read error.
   */
  [[nodiscard]] bool read_line(std::string& out) const;

  /**
   * @brief Reads child output lines until a woof::server listening port logs.
   *
   * @param address       Expected bind address (defaults to "127.0.0.1").
   * @param captured_logs Optional buffer appended with all lines read.
   *
   * @return Bound TCP port in [1, 65535], or 0 if EOF occurred first.
   */
  [[nodiscard]] std::uint16_t wait_for_listening_port(
      std::string_view address = "127.0.0.1",
      std::string* captured_logs = nullptr) const;

  /**
   * @brief Sends POSIX signal sig to the running child process, if any.
   */
  void send_signal(int sig) const;

  /**
   * @brief Waits for the child process to exit and returns its exit code.
   *
   * @return Exit status, 128 + signal number if terminated by signal, or -1 if
   *   no child process is active.
   */
  int wait_exit();

  /**
   * @brief Reads and returns all remaining combined stdout/stderr until EOF.
   */
  std::string drain_output() const;

private:
  pid_t _pid = -1;
  int _read_fd = -1;
};

} // namespace woof::testing
