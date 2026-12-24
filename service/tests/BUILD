load("@protobuf//bazel:cc_proto_library.bzl", "cc_proto_library")
load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")
load("@rules_proto//proto:defs.bzl", "proto_library")
load("@rules_shell//shell:sh_test.bzl", "sh_test")
load(
    "//service:defs.bzl",
    "woof_grpc",
    "woof_node",
    "woof_server",
    "woof_service_client",
)
load(":manifest.bzl", "manifest")
load(":woof_server_analysis_test.bzl", "woof_server_analysis_test_suite")

proto_library(
    name = "test_service_proto",
    srcs = ["test_service.proto"],
)

cc_proto_library(
    name = "test_service_cc_proto",
    deps = [":test_service_proto"],
)

woof_grpc(
    name = "test_service_cc_grpc",
    srcs = [":test_service_proto"],
    deps = [":test_service_cc_proto"],
)

cc_test(
    name = "woof_grpc_test",
    size = "small",
    srcs = ["woof_grpc_test.cc"],
    deps = [
        ":test_service_cc_grpc",
        ":test_service_cc_proto",
        "//woof/context",
        "//woof/service:handler",
        "@googletest//:gtest_main",
    ],
)

cc_library(
    name = "test_config",
    srcs = ["test_config.cc"],
    alwayslink = True,
    deps = [
        "//woof/service:config",
    ],
)

cc_library(
    name = "test_handler",
    srcs = ["test_handler.cc"],
    alwayslink = True,
    deps = [
        ":test_service_cc_grpc",
        ":test_service_cc_proto",
        "//woof/co:future",
        "//woof/context",
        "//woof/errors:status",
        "//woof/flags",
        "//woof/service:handler",
    ],
)

woof_node(
    config = ":test_config",
    handlers = [":test_handler"],
    manifest = manifest,
    service_grpc = ":test_service_cc_grpc",
)

sh_test(
    name = "woof_node_test",
    size = "small",
    srcs = ["woof_node_test.sh"],
    args = ["$(rootpaths :node)"],
    data = [":node"],
)

woof_server(
    name = "test_server_bin",
    services = [":node"],
)

woof_server_analysis_test_suite(
    name = "woof_server_analysis_tests",
)

cc_test(
    name = "woof_server_test",
    size = "small",
    srcs = ["woof_server_test.cc"],
    args = ["$(rootpath :test_server_bin)"],
    data = [":test_server_bin"],
    deps = [
        ":test_service_cc_grpc",
        ":test_service_cc_proto",
        "//woof/co:event_engine_scheduler",
        "//woof/co:future",
        "//woof/co:sync_wait",
        "//woof/context:context_container",
        "//woof/context:context_registry",
        "//woof/errors:status",
        "//woof/testing:child_process",
        "@googletest//:gtest",
    ],
)

woof_service_client(
    name = "test_client",
    server = ":test_server_bin",
    service = ":node",
)

cc_test(
    name = "woof_client_test",
    size = "small",
    srcs = ["woof_client_test.cc"],
    deps = [
        ":test_client",
        "//woof/co:inline_scheduler",
        "//woof/co:sync_wait",
        "//woof/context:context_container",
        "//woof/context:context_registry",
        "//woof/flags",
        "//woof/service:handler",
        "@googletest//:gtest_main",
    ],
)
