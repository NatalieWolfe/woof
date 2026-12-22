load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")

cc_library(
    name = "fixed_string",
    hdrs = ["fixed_string.h"],
    visibility = ["//woof:__subpackages__"],
)

cc_test(
    name = "fixed_string_test",
    size = "small",
    srcs = ["fixed_string_test.cc"],
    deps = [
        ":fixed_string",
        "@googletest//:gtest_main",
    ],
)
