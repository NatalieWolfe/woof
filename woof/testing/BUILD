load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")

cc_library(
    name = "child_process",
    testonly = True,
    srcs = ["child_process.cc"],
    hdrs = ["child_process.h"],
    visibility = ["//visibility:public"],
)

cc_test(
    name = "child_process_test",
    size = "small",
    srcs = ["child_process_test.cc"],
    deps = [
        ":child_process",
        "@googletest//:gtest_main",
    ],
)

cc_library(
    name = "test_server",
    testonly = True,
    srcs = ["test_server.cc"],
    hdrs = ["test_server.h"],
    implementation_deps = [
        "//woof/flags:parser",
    ],
    visibility = ["//visibility:public"],
    deps = [
        "//woof/co:inline_scheduler",
        "//woof/co:scheduler",
        "//woof/co:sync_wait",
        "//woof/context",
        "//woof/context:context_container",
        "//woof/context:context_registry",
        "//woof/errors:status",
        "//woof/service:call_options",
        "//woof/service:cancellation",
        "//woof/service:config",
        "//woof/service:handler",
        "//woof/service:rpc_metadata",
        "//woof/service:rpc_observer",
    ],
)

cc_test(
    name = "test_server_test",
    size = "small",
    srcs = ["test_server_test.cc"],
    deps = [
        ":test_server",
        "//woof/co:event_engine_scheduler",
        "//woof/co:future",
        "//woof/co:inline_scheduler",
        "//woof/co:sleep",
        "//woof/context",
        "//woof/context:context_registry",
        "//woof/errors:status",
        "//woof/flags",
        "//woof/flags:scoped_override",
        "//woof/service:call_options",
        "//woof/service:cancellation",
        "//woof/service:config",
        "//woof/service:handler",
        "//woof/service:rpc_metadata",
        "//woof/service:rpc_observer",
        "@googletest//:gtest_main",
    ],
)
