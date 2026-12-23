load("@protobuf//bazel:cc_proto_library.bzl", "cc_proto_library")
load("@rules_cc//cc:defs.bzl", "cc_test")
load("@rules_proto//proto:defs.bzl", "proto_library")
load("//service:defs.bzl", "woof_grpc")

proto_library(
    name = "test_service_proto",
    srcs = ["test_service.proto"],
)

cc_proto_library(
    name = "test_service_cc_proto",
    deps = [":test_service_proto"],
)

woof_grpc(
    name = "test_service_cc_grpc",
    srcs = [":test_service_proto"],
    deps = [":test_service_cc_proto"],
)

cc_test(
    name = "woof_grpc_test",
    size = "small",
    srcs = ["woof_grpc_test.cc"],
    deps = [
        ":test_service_cc_grpc",
        ":test_service_cc_proto",
        "//woof/context:context",
        "//woof/service:handler",
        "@googletest//:gtest_main",
    ],
)
