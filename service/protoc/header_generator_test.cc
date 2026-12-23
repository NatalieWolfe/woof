#include "service/protoc/header_generator.h"

#include <string>
#include <vector>

#include "google/protobuf/descriptor.h"
#include "google/protobuf/descriptor.pb.h"
#include "gtest/gtest.h"

#include "service/protoc/naming.h"

namespace woof::protoc {
namespace {

// Builds a FileDescriptor inside pool from a FileDescriptorProto.
const google::protobuf::FileDescriptor* _build_file_descriptor(
    google::protobuf::DescriptorPool& pool,
    const google::protobuf::FileDescriptorProto& file_proto) {
  return pool.BuildFile(file_proto);
}

// Populates a FileDescriptorProto with EchoRequest, EchoResponse, and service.
google::protobuf::FileDescriptorProto _make_echo_file_proto(
    bool client_streaming = false, bool server_streaming = false) {
  google::protobuf::FileDescriptorProto file_proto;
  file_proto.set_name("examples/echo/proto/example_service.proto");
  file_proto.set_package("woof.example");
  file_proto.set_syntax("proto3");

  auto* req_msg = file_proto.add_message_type();
  req_msg->set_name("EchoRequest");
  auto* req_field = req_msg->add_field();
  req_field->set_name("in");
  req_field->set_number(1);
  req_field->set_label(google::protobuf::FieldDescriptorProto::LABEL_OPTIONAL);
  req_field->set_type(google::protobuf::FieldDescriptorProto::TYPE_STRING);

  auto* resp_msg = file_proto.add_message_type();
  resp_msg->set_name("EchoResponse");
  auto* resp_field = resp_msg->add_field();
  resp_field->set_name("out");
  resp_field->set_number(1);
  resp_field->set_label(google::protobuf::FieldDescriptorProto::LABEL_OPTIONAL);
  resp_field->set_type(google::protobuf::FieldDescriptorProto::TYPE_STRING);

  auto* service = file_proto.add_service();
  service->set_name("ExampleService");
  auto* method = service->add_method();
  method->set_name("Echo");
  method->set_input_type(".woof.example.EchoRequest");
  method->set_output_type(".woof.example.EchoResponse");
  method->set_client_streaming(client_streaming);
  method->set_server_streaming(server_streaming);

  return file_proto;
}

class HeaderGeneratorTest : public ::testing::Test {};

TEST_F(HeaderGeneratorTest, NamingConversionsHandleAcronymsAndSuffixes) {
  EXPECT_EQ(to_snake_case("Echo"), "echo");
  EXPECT_EQ(to_snake_case("ExampleService"), "example_service");
  EXPECT_EQ(to_snake_case("HTTPServer"), "http_server");
  EXPECT_EQ(to_snake_case("GetUserID"), "get_user_id");
  EXPECT_EQ(to_snake_case("RPC2Handler"), "rpc2_handler");
  EXPECT_EQ(to_snake_case("already_snake_case"), "already_snake_case");

  EXPECT_EQ(proto_package_to_cpp_namespace("woof.example"), "woof::example");
  EXPECT_EQ(proto_package_to_cpp_namespace(""), "");
  EXPECT_EQ(
      split_proto_package("a.b.c"), (std::vector<std::string>{"a", "b", "c"}));

  EXPECT_EQ(service_to_client_name("ExampleService"), "example_client");
  EXPECT_EQ(service_to_client_name("UserAuthService"), "user_auth_client");
  EXPECT_EQ(service_to_client_name("Greeter"), "greeter_client");
  EXPECT_EQ(service_to_client_name("Service"), "service_client");

  EXPECT_EQ(
      strip_proto_extension("examples/echo/proto/example_service.proto"),
      "examples/echo/proto/example_service");
  EXPECT_EQ(strip_proto_extension("no_ext"), "no_ext");

  EXPECT_EQ(
      proto_qualified_name_to_cpp_type(
          "woof.example", "woof.example.EchoRequest"),
      "::woof::example::EchoRequest");
  EXPECT_EQ(
      proto_qualified_name_to_cpp_type(
          "woof.example", "woof.example.Outer.Inner"),
      "::woof::example::Outer_Inner");
}

TEST_F(HeaderGeneratorTest, GeneratesUnaryHeaderWithoutGrpcIncludes) {
  google::protobuf::DescriptorPool pool;
  const google::protobuf::FileDescriptor* file =
      _build_file_descriptor(pool, _make_echo_file_proto());
  ASSERT_NE(file, nullptr);

  std::string output;
  std::string error;
  ASSERT_TRUE(generate_header(file, &output, &error)) << error;
  EXPECT_TRUE(error.empty());

  // Strict gRPC header isolation check.
  EXPECT_EQ(output.find("<grpcpp/"), std::string::npos);
  EXPECT_EQ(output.find("<grpc/"), std::string::npos);
  EXPECT_EQ(output.find(".grpc.pb.h"), std::string::npos);

  // Expected structure and types.
  EXPECT_NE(output.find("#pragma once"), std::string::npos);
  EXPECT_NE(
      output.find("#include \"examples/echo/proto/example_service.pb.h\""),
      std::string::npos);
  EXPECT_NE(output.find("namespace woof::example {"), std::string::npos);
  EXPECT_NE(output.find("struct example_service {"), std::string::npos);
  EXPECT_NE(output.find("\"woof.example.ExampleService\""), std::string::npos);
  EXPECT_NE(output.find("struct echo {"), std::string::npos);
  EXPECT_NE(
      output.find("using service_type = example_service;"), std::string::npos);
  EXPECT_NE(
      output.find("using request_type = ::woof::example::EchoRequest;"),
      std::string::npos);
  EXPECT_NE(
      output.find("using response_type = ::woof::example::EchoResponse;"),
      std::string::npos);
  EXPECT_NE(
      output.find("\"/woof.example.ExampleService/Echo\""), std::string::npos);
  EXPECT_NE(output.find("descriptor();"), std::string::npos);
  EXPECT_NE(
      output.find("class example_client : public ::woof::request_context<>"),
      std::string::npos);
  EXPECT_NE(
      output.find("virtual ::woof::future<::woof::example::EchoResponse>"),
      std::string::npos);
  EXPECT_NE(output.find("echo("), std::string::npos);
  EXPECT_NE(
      output.find(
          "void register_example_client("
          "std::function<std::string()> target_fn);"),
      std::string::npos);
}

TEST_F(HeaderGeneratorTest, RejectsClientAndServerStreamingRpcs) {
  {
    google::protobuf::DescriptorPool pool;
    const google::protobuf::FileDescriptor* file =
        _build_file_descriptor(pool, _make_echo_file_proto(true, false));
    ASSERT_NE(file, nullptr);

    std::string output;
    std::string error;
    EXPECT_FALSE(generate_header(file, &output, &error));
    EXPECT_NE(error.find("streaming"), std::string::npos);
    EXPECT_NE(error.find("ExampleService.Echo"), std::string::npos);
  }
  {
    google::protobuf::DescriptorPool pool;
    const google::protobuf::FileDescriptor* file =
        _build_file_descriptor(pool, _make_echo_file_proto(false, true));
    ASSERT_NE(file, nullptr);

    std::string output;
    std::string error;
    EXPECT_FALSE(generate_header(file, &output, &error));
    EXPECT_NE(error.find("streaming"), std::string::npos);
    EXPECT_NE(error.find("ExampleService.Echo"), std::string::npos);
  }
}

} // namespace
} // namespace woof::protoc
