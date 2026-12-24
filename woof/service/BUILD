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

cc_library(
    name = "cancellation",
    srcs = ["cancellation.cc"],
    hdrs = ["cancellation.h"],
    alwayslink = True,
    implementation_deps = [
        "//woof/context:context_registry",
    ],
    visibility = ["//visibility:public"],
    deps = [
        "//woof/context",
    ],
)

cc_test(
    name = "cancellation_test",
    size = "small",
    srcs = ["cancellation_test.cc"],
    deps = [
        ":cancellation",
        "//woof/co:inline_scheduler",
        "//woof/co:sync_wait",
        "//woof/context:context_container",
        "@googletest//:gtest_main",
    ],
)

cc_library(
    name = "rpc_metadata",
    srcs = ["rpc_metadata.cc"],
    hdrs = ["rpc_metadata.h"],
    alwayslink = True,
    implementation_deps = [
        "//woof/context:context_registry",
    ],
    visibility = ["//visibility:public"],
    deps = [
        "//woof/context",
    ],
)

cc_test(
    name = "rpc_metadata_test",
    size = "small",
    srcs = ["rpc_metadata_test.cc"],
    deps = [
        ":rpc_metadata",
        "//woof/co:inline_scheduler",
        "//woof/co:sync_wait",
        "//woof/context:context_container",
        "@googletest//:gtest_main",
    ],
)

cc_library(
    name = "call_options",
    hdrs = ["call_options.h"],
    visibility = ["//visibility:public"],
)

cc_library(
    name = "handler",
    srcs = ["handler.cc"],
    hdrs = ["handler.h"],
    visibility = ["//visibility:public"],
    deps = [
        "//woof/co:future",
        "//woof/context",
        "//woof/context:context_container",
        "//woof/context:context_registry",
    ],
)

cc_test(
    name = "handler_test",
    size = "small",
    srcs = ["handler_test.cc"],
    deps = [
        ":call_options",
        ":cancellation",
        ":handler",
        ":rpc_metadata",
        "//woof/co:future",
        "//woof/co:inline_scheduler",
        "//woof/co:sync_wait",
        "//woof/context",
        "//woof/context:context_container",
        "//woof/context:context_registry",
        "@googletest//:gtest_main",
    ],
)

cc_library(
    name = "credentials_provider",
    srcs = ["credentials_provider.cc"],
    hdrs = ["credentials_provider.h"],
    alwayslink = True,
    implementation_deps = [
        "//woof/context:context_registry",
    ],
    visibility = ["//visibility:public"],
    deps = [
        "//woof/context",
    ],
)

cc_test(
    name = "credentials_provider_test",
    size = "small",
    srcs = ["credentials_provider_test.cc"],
    deps = [
        ":credentials_provider",
        "//woof/co:inline_scheduler",
        "//woof/co:sync_wait",
        "//woof/context",
        "//woof/context:context_container",
        "//woof/context:context_registry",
        "@googletest//:gtest_main",
    ],
)

cc_library(
    name = "rpc_observer",
    srcs = ["rpc_observer.cc"],
    hdrs = ["rpc_observer.h"],
    visibility = ["//visibility:public"],
    deps = [
        "//woof/context",
        "//woof/errors:status",
    ],
)

cc_test(
    name = "rpc_observer_test",
    size = "small",
    srcs = ["rpc_observer_test.cc"],
    deps = [
        ":rpc_observer",
        "//woof/co:inline_scheduler",
        "//woof/co:sync_wait",
        "//woof/context",
        "//woof/context:context_container",
        "//woof/context:context_registry",
        "//woof/errors:status",
        "@googletest//:gtest_main",
    ],
)

cc_library(
    name = "grpc_bridge",
    srcs = ["grpc_bridge.cc"],
    hdrs = ["grpc_bridge.h"],
    visibility = ["//visibility:public"],
    deps = [
        ":call_options",
        ":cancellation",
        ":credentials_provider",
        ":handler",
        ":rpc_metadata",
        ":rpc_observer",
        "//woof/co:event_engine_scheduler",
        "//woof/co:future",
        "//woof/co:scheduler",
        "//woof/context:context_container",
        "//woof/errors:grpc_status",
        "//woof/errors:status",
        "@abseil-cpp//absl/log",
        "@grpc//:grpc++",
    ],
)

cc_test(
    name = "grpc_bridge_test",
    size = "small",
    srcs = ["grpc_bridge_test.cc"],
    deps = [
        ":call_options",
        ":cancellation",
        ":credentials_provider",
        ":grpc_bridge",
        ":handler",
        ":rpc_metadata",
        ":rpc_observer",
        "//woof/co:event_engine_scheduler",
        "//woof/co:future",
        "//woof/co:inline_scheduler",
        "//woof/co:sleep",
        "//woof/co:sync_wait",
        "//woof/co:when_all",
        "//woof/context:context_container",
        "//woof/context:context_registry",
        "//woof/errors:grpc_status",
        "//woof/errors:status",
        "@googletest//:gtest_main",
        "@grpc//:grpc++",
    ],
)

cc_library(
    name = "server",
    srcs = ["server.cc"],
    hdrs = ["server.h"],
    implementation_deps = [
        ":credentials_provider",
        ":grpc_bridge",
        ":rpc_observer",
        "//woof/co:event_engine_scheduler",
        "//woof/co:sync_wait",
        "//woof/context:context_registry",
        "//woof/flags",
        "//woof/flags:parser",
        "@abseil-cpp//absl/log",
        "@grpc//:grpc++",
    ],
    visibility = ["//visibility:public"],
    deps = [
        ":handler",
        "//woof/co:scheduler",
        "//woof/context:context_container",
    ],
)

cc_test(
    name = "server_test",
    size = "small",
    srcs = ["server_test.cc"],
    deps = [
        ":call_options",
        ":grpc_bridge",
        ":handler",
        ":server",
        "//woof/co:future",
        "//woof/co:inline_scheduler",
        "//woof/co:sleep",
        "//woof/co:sync_wait",
        "//woof/context",
        "//woof/context:context_registry",
        "//woof/flags",
        "//woof/flags:scoped_override",
        "@googletest//:gtest_main",
        "@grpc//:grpc++",
    ],
)
