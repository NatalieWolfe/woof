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

cc_library(
    name = "context_registry",
    srcs = ["context_registry.cc"],
    hdrs = ["context_registry.h"],
    visibility = ["//visibility:public"],
    deps = [
        ":context",
        "//woof/co:future",
    ],
)

cc_test(
    name = "context_registry_test",
    size = "small",
    srcs = ["context_registry_test.cc"],
    deps = [
        ":context",
        ":context_registry",
        "//woof/co:future",
        "//woof/co:inline_scheduler",
        "//woof/co:sync_wait",
        "//woof/co:yield",
        "@googletest//:gtest_main",
    ],
)

cc_library(
    name = "context_container",
    srcs = ["context_container.cc"],
    hdrs = ["context_container.h"],
    visibility = ["//visibility:public"],
    deps = [
        ":context",
        ":context_registry",
        "//woof/co:future",
        "//woof/co:scheduler",
    ],
)

cc_test(
    name = "context_container_server_test",
    size = "small",
    srcs = ["context_container_server_test.cc"],
    deps = [
        ":context",
        ":context_container",
        ":context_registry",
        "//woof/co:event_engine_scheduler",
        "//woof/co:future",
        "//woof/co:inline_scheduler",
        "//woof/co:sleep",
        "//woof/co:sync_wait",
        "//woof/co:yield",
        "@googletest//:gtest_main",
    ],
)

cc_test(
    name = "context_container_request_test",
    size = "small",
    srcs = ["context_container_request_test.cc"],
    deps = [
        ":context",
        ":context_container",
        ":context_registry",
        "//woof/co:event_engine_scheduler",
        "//woof/co:future",
        "//woof/co:inline_scheduler",
        "//woof/co:sleep",
        "//woof/co:sync_wait",
        "//woof/co:when_all",
        "//woof/co:yield",
        "@googletest//:gtest_main",
    ],
)
