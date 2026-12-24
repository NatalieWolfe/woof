load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")

cc_library(
    name = "config",
    srcs = ["config.cc"],
    hdrs = ["config.h"],
    implementation_deps = [
        "//woof/flags:parser",
    ],
    visibility = ["//visibility:public"],
)

cc_test(
    name = "config_test",
    size = "small",
    srcs = ["config_test.cc"],
    deps = [
        ":config",
        "//woof/flags",
        "//woof/flags:parser",
        "@googletest//:gtest_main",
    ],
)
