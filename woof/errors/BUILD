load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")

cc_library(
    name = "status",
    srcs = ["status.cc"],
    hdrs = ["status.h"],
    visibility = ["//visibility:public"],
)

cc_library(
    name = "grpc_status",
    srcs = ["grpc_status.cc"],
    hdrs = ["grpc_status.h"],
    implementation_deps = [
        "@abseil-cpp//absl/log",
    ],
    visibility = ["//woof:__subpackages__"],
    deps = [
        ":status",
        "@grpc//:grpc++",
    ],
)

cc_test(
    name = "status_test",
    size = "small",
    srcs = ["status_test.cc"],
    deps = [
        ":status",
        "@googletest//:gtest_main",
    ],
)
