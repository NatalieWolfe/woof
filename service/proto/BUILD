load("@protobuf//bazel:cc_proto_library.bzl", "cc_proto_library")
load("@rules_cc//cc:defs.bzl", "cc_test")
load("@rules_proto//proto:defs.bzl", "proto_library")

exports_files(
    ["manifest.proto"],
    visibility = ["//service:__subpackages__"],
)

proto_library(
    name = "manifest_proto",
    srcs = ["manifest.proto"],
    visibility = ["//service:__subpackages__"],
)

cc_proto_library(
    name = "manifest_cc_proto",
    visibility = ["//service:__subpackages__"],
    deps = [":manifest_proto"],
)

cc_test(
    name = "manifest_test",
    size = "small",
    srcs = ["manifest_test.cc"],
    deps = [
        ":manifest_cc_proto",
        "@googletest//:gtest_main",
        "@protobuf",
    ],
)
