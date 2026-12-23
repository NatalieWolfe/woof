load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")

cc_library(
    name = "context",
    hdrs = [
        "context.h",
        "dependencies.h",
    ],
    visibility = ["//visibility:public"],
)

cc_test(
    name = "context_test",
    size = "small",
    srcs = ["context_test.cc"],
    deps = [
        ":context",
        "@googletest//:gtest_main",
    ],
)
