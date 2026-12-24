#include "woof/testing/child_process.h"

#include <csignal>
#include <stdexcept>
#include <string>

#include "gtest/gtest.h"

namespace woof::testing {
namespace {

TEST(ChildProcessTest, ParsesListeningPortFromLogLine) {
  EXPECT_EQ(
      parse_listening_port("I123 woof::server listening on 127.0.0.1:41234\n"),
      41234);
  EXPECT_EQ(
      parse_listening_port(
          "woof::server listening on 0.0.0.0:50051", "0.0.0.0"),
      50051);
  EXPECT_EQ(parse_listening_port("unrelated log line"), 0);
  EXPECT_EQ(parse_listening_port("woof::server listening on 127.0.0.1:0"), 0);
  EXPECT_EQ(
      parse_listening_port("woof::server listening on 127.0.0.1:70000"), 0);
}

TEST(ChildProcessTest, RejectsEmptyArgs) {
  EXPECT_THROW(child_process({}), std::invalid_argument);
  EXPECT_THROW(child_process({""}), std::invalid_argument);
}

TEST(ChildProcessTest, CapturesLinesAndExitStatus) {
  child_process proc({"/bin/sh", "-c", "echo first; echo second >&2"});
  std::string line;
  ASSERT_TRUE(proc.read_line(line));
  EXPECT_EQ(line, "first\n");
  EXPECT_EQ(proc.drain_output(), "second\n");
  EXPECT_EQ(proc.wait_exit(), 0);
}

TEST(ChildProcessTest, WaitsForListeningPortAndStopsOnSignal) {
  child_process proc(
      {"/bin/sh",
       "-c",
       "echo 'booting'; echo 'woof::server listening on 127.0.0.1:12345'; "
       "sleep 30"});
  std::string logs;
  EXPECT_EQ(proc.wait_for_listening_port("127.0.0.1", &logs), 12345);
  EXPECT_NE(logs.find("booting"), std::string::npos);

  proc.send_signal(SIGTERM);
  EXPECT_EQ(proc.wait_exit(), 128 + SIGTERM);
}

} // namespace
} // namespace woof::testing
