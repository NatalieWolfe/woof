#include "service/protoc/cc_generator.h"

#include <string>

#include "google/protobuf/descriptor.h"
#include "google/protobuf/descriptor.pb.h"
#include "gtest/gtest.h"

namespace woof::protoc {
namespace {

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

class CcGeneratorTest : public ::testing::Test {};

TEST_F(CcGeneratorTest, GeneratesUnaryServiceAndClientBridges) {
  google::protobuf::DescriptorPool pool;
  const google::protobuf::FileDescriptor* file =
      pool.BuildFile(_make_echo_file_proto());
  ASSERT_NE(file, nullptr);

  std::string output;
  std::string error;
  ASSERT_TRUE(generate_cc(file, &output, &error)) << error;
  EXPECT_TRUE(error.empty());

  // Includes generated header, gRPC header, and runtime bridge.
  EXPECT_NE(
      output.find("#include \"examples/echo/proto/example_service.woof.h\""),
      std::string::npos);
  EXPECT_NE(
      output.find("#include \"examples/echo/proto/example_service.grpc.pb.h\""),
      std::string::npos);
  EXPECT_NE(output.find("#include \"grpcpp/grpcpp.h\""), std::string::npos);
  EXPECT_NE(
      output.find("#include \"woof/service/grpc_bridge.h\""),
      std::string::npos);

  // Server CallbackService bridge and static service registration.
  EXPECT_NE(
      output.find("public ::woof::example::ExampleService::CallbackService"),
      std::string::npos);
  EXPECT_NE(
      output.find("::woof::service_internal::handle_unary_rpc("),
      std::string::npos);
  EXPECT_NE(
      output.find("::woof::service_registry<example_service>"),
      std::string::npos);
  EXPECT_NE(output.find("example_service::descriptor()"), std::string::npos);

  // Client channel server_context, impl, and context_registry registration.
  EXPECT_NE(
      output.find("class _example_client_channel final"), std::string::npos);
  EXPECT_NE(
      output.find(
          "::woof::server_context<\n"
          "          ::woof::dependencies<::woof::credentials_provider>>"),
      std::string::npos);
  EXPECT_NE(output.find("make_grpc_channel_credentials"), std::string::npos);
  EXPECT_NE(
      output.find("class _example_client_impl final : public example_client"),
      std::string::npos);
  EXPECT_NE(
      output.find("return ::woof::service_internal::invoke_unary_rpc<"),
      std::string::npos);
  EXPECT_NE(
      output.find("[stub = _channel.stub(), request_copy = request]("),
      std::string::npos);
  EXPECT_EQ(output.find("co_await"), std::string::npos);
  EXPECT_EQ(output.find("co_return"), std::string::npos);
  EXPECT_NE(output.find("stub->async()->Echo("), std::string::npos);
  EXPECT_NE(
      output.find(
          "void register_example_client("
          "std::function<std::string()> target_fn)"),
      std::string::npos);
  EXPECT_NE(
      output.find("::woof::context_registry<_example_client_channel>"),
      std::string::npos);
  EXPECT_NE(
      output.find("::woof::context_registry<example_client>"),
      std::string::npos);
}

TEST_F(CcGeneratorTest, RejectsClientAndServerStreamingRpcs) {
  {
    google::protobuf::DescriptorPool pool;
    const google::protobuf::FileDescriptor* file =
        pool.BuildFile(_make_echo_file_proto(true, false));
    ASSERT_NE(file, nullptr);

    std::string output;
    std::string error;
    EXPECT_FALSE(generate_cc(file, &output, &error));
    EXPECT_NE(error.find("streaming"), std::string::npos);
    EXPECT_NE(error.find("ExampleService.Echo"), std::string::npos);
  }
  {
    google::protobuf::DescriptorPool pool;
    const google::protobuf::FileDescriptor* file =
        pool.BuildFile(_make_echo_file_proto(false, true));
    ASSERT_NE(file, nullptr);

    std::string output;
    std::string error;
    EXPECT_FALSE(generate_cc(file, &output, &error));
    EXPECT_NE(error.find("streaming"), std::string::npos);
    EXPECT_NE(error.find("ExampleService.Echo"), std::string::npos);
  }
}

TEST_F(CcGeneratorTest, EmitsMinimalSourceWhenProtoHasNoServices) {
  google::protobuf::FileDescriptorProto file_proto;
  file_proto.set_name("examples/common/types.proto");
  file_proto.set_package("woof.common");
  file_proto.set_syntax("proto3");
  auto* msg = file_proto.add_message_type();
  msg->set_name("Empty");

  google::protobuf::DescriptorPool pool;
  const google::protobuf::FileDescriptor* file = pool.BuildFile(file_proto);
  ASSERT_NE(file, nullptr);

  std::string output;
  std::string error;
  ASSERT_TRUE(generate_cc(file, &output, &error)) << error;
  EXPECT_NE(
      output.find("#include \"examples/common/types.woof.h\""),
      std::string::npos);
  EXPECT_EQ(output.find("<grpcpp/"), std::string::npos);
}

} // namespace
} // namespace woof::protoc
