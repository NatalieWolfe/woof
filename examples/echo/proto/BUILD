load("@protobuf//bazel:cc_proto_library.bzl", "cc_proto_library")
load("@rules_proto//proto:defs.bzl", "proto_library")
load("//service:defs.bzl", "woof_grpc")

proto_library(
    name = "example_service_proto",
    srcs = ["example_service.proto"],
)

cc_proto_library(
    name = "example_service_cc_proto",
    visibility = ["//examples/echo:__subpackages__"],
    deps = [":example_service_proto"],
)

woof_grpc(
    name = "example_service_cc_grpc",
    srcs = [":example_service_proto"],
    visibility = ["//examples/echo:__subpackages__"],
    deps = [":example_service_cc_proto"],
)
