#include <string>

#include "google/protobuf/text_format.h"
#include "gtest/gtest.h"

#include "service/proto/manifest.pb.h"

namespace woof {
namespace {

class ManifestTest : public ::testing::Test {};

TEST_F(ManifestTest, ParsesTextFormatManifest) {
  const std::string textproto = R"pb(
    package: "//examples/echo/service"
    type: EXECUTABLE
    service: "woof.example.ExampleService"
    dep_packages: "//examples/echo/proto"
    dep_packages: "//woof/service"
    declared_flags: "echo_prefix"
    declared_flags: "echo_suffix"
  )pb";

  Manifest manifest;
  ASSERT_TRUE(
      google::protobuf::TextFormat::ParseFromString(textproto, &manifest));

  EXPECT_EQ(manifest.package(), "//examples/echo/service");
  EXPECT_EQ(manifest.type(), NodeType::EXECUTABLE);
  EXPECT_EQ(manifest.service(), "woof.example.ExampleService");
  ASSERT_EQ(manifest.dep_packages_size(), 2);
  EXPECT_EQ(manifest.dep_packages(0), "//examples/echo/proto");
  EXPECT_EQ(manifest.dep_packages(1), "//woof/service");
  ASSERT_EQ(manifest.declared_flags_size(), 2);
  EXPECT_EQ(manifest.declared_flags(0), "echo_prefix");
  EXPECT_EQ(manifest.declared_flags(1), "echo_suffix");
}

TEST_F(ManifestTest, RoundTripsBinarySerialization) {
  Manifest original;
  original.set_package("//service/tests");
  original.set_type(NodeType::LIBRARY);
  original.set_service("woof.tests.TestService");
  original.add_dep_packages("//woof/co");
  original.add_declared_flags("test_flag");

  std::string serialized;
  ASSERT_TRUE(original.SerializeToString(&serialized));

  Manifest decoded;
  ASSERT_TRUE(decoded.ParseFromString(serialized));
  EXPECT_EQ(decoded.package(), original.package());
  EXPECT_EQ(decoded.type(), NodeType::LIBRARY);
  EXPECT_EQ(decoded.service(), original.service());
  ASSERT_EQ(decoded.dep_packages_size(), 1);
  EXPECT_EQ(decoded.dep_packages(0), "//woof/co");
  ASSERT_EQ(decoded.declared_flags_size(), 1);
  EXPECT_EQ(decoded.declared_flags(0), "test_flag");
}

} // namespace
} // namespace woof
