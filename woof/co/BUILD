load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")

cc_library(
    name = "inline_scheduler",
    srcs = ["inline_scheduler.cc"],
    hdrs = ["inline_scheduler.h"],
    visibility = ["//visibility:public"],
    deps = [
        ":scheduler",
    ],
)

cc_test(
    name = "inline_scheduler_test",
    size = "small",
    srcs = ["inline_scheduler_test.cc"],
    deps = [
        ":inline_scheduler",
        "@googletest//:gtest_main",
    ],
)

cc_library(
    name = "scheduler",
    hdrs = ["scheduler.h"],
    visibility = ["//visibility:public"],
)
