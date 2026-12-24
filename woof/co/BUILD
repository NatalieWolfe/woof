load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")

cc_library(
    name = "event_engine_scheduler",
    srcs = ["event_engine_scheduler.cc"],
    hdrs = ["event_engine_scheduler.h"],
    implementation_deps = [
        "@grpc//:grpc++",
    ],
    visibility = ["//visibility:public"],
    deps = [
        ":scheduler",
    ],
)

cc_test(
    name = "event_engine_scheduler_test",
    size = "small",
    srcs = ["event_engine_scheduler_test.cc"],
    deps = [
        ":event_engine_scheduler",
        ":scheduler",
        "@googletest//:gtest_main",
    ],
)

cc_library(
    name = "future",
    hdrs = ["future.h"],
    visibility = ["//visibility:public"],
    deps = [
        ":event_engine_scheduler",
        ":scheduler",
    ],
)

cc_test(
    name = "future_test",
    size = "small",
    srcs = ["future_test.cc"],
    deps = [
        ":future",
        ":inline_scheduler",
        "@googletest//:gtest_main",
    ],
)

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

cc_library(
    name = "sleep",
    hdrs = ["sleep.h"],
    visibility = ["//visibility:public"],
    deps = [
        ":event_engine_scheduler",
        ":future",
        ":scheduler",
    ],
)

cc_test(
    name = "sleep_test",
    size = "small",
    srcs = ["sleep_test.cc"],
    deps = [
        ":future",
        ":inline_scheduler",
        ":sleep",
        ":sync_wait",
        "@googletest//:gtest_main",
    ],
)

cc_library(
    name = "sync_wait",
    hdrs = ["sync_wait.h"],
    visibility = ["//visibility:public"],
    deps = [
        ":event_engine_scheduler",
        ":future",
        ":scheduler",
    ],
)

cc_test(
    name = "sync_wait_test",
    size = "small",
    srcs = ["sync_wait_test.cc"],
    deps = [
        ":future",
        ":inline_scheduler",
        ":scheduler",
        ":sync_wait",
        "@googletest//:gtest_main",
    ],
)

cc_library(
    name = "when_all",
    hdrs = ["when_all.h"],
    visibility = ["//visibility:public"],
    deps = [
        ":event_engine_scheduler",
        ":future",
        ":scheduler",
    ],
)

cc_test(
    name = "when_all_test",
    size = "small",
    srcs = ["when_all_test.cc"],
    deps = [
        ":future",
        ":inline_scheduler",
        ":sync_wait",
        ":when_all",
        "@googletest//:gtest_main",
    ],
)

cc_library(
    name = "yield",
    hdrs = ["yield.h"],
    visibility = ["//visibility:public"],
    deps = [
        ":event_engine_scheduler",
        ":future",
        ":scheduler",
    ],
)

cc_test(
    name = "yield_test",
    size = "small",
    srcs = ["yield_test.cc"],
    deps = [
        ":future",
        ":inline_scheduler",
        ":sync_wait",
        ":when_all",
        ":yield",
        "@googletest//:gtest_main",
    ],
)
