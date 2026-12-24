load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library", "cc_test")

cc_library(
    name = "naming",
    srcs = ["naming.cc"],
    hdrs = ["naming.h"],
)

cc_library(
    name = "header_generator",
    srcs = ["header_generator.cc"],
    hdrs = ["header_generator.h"],
    deps = [
        ":naming",
        "@protobuf",
    ],
)

cc_test(
    name = "header_generator_test",
    size = "small",
    srcs = ["header_generator_test.cc"],
    deps = [
        ":header_generator",
        ":naming",
        "@googletest//:gtest_main",
        "@protobuf",
    ],
)

cc_library(
    name = "cc_generator",
    srcs = ["cc_generator.cc"],
    hdrs = ["cc_generator.h"],
    deps = [
        ":naming",
        "@protobuf",
    ],
)

cc_test(
    name = "cc_generator_test",
    size = "small",
    srcs = ["cc_generator_test.cc"],
    deps = [
        ":cc_generator",
        "@googletest//:gtest_main",
        "@protobuf",
    ],
)

cc_binary(
    name = "protoc_gen_woof",
    srcs = ["protoc_gen_woof.cc"],
    visibility = ["//visibility:public"],
    deps = [
        ":cc_generator",
        ":header_generator",
        ":naming",
        "@protobuf",
        "@protobuf//src/google/protobuf/compiler:code_generator",
        "@protobuf//src/google/protobuf/compiler:plugin",
    ],
)
