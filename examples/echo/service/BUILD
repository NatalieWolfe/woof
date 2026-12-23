load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")
load("@woof//service:defs.bzl", "woof_node")
load(":manifest.bzl", "manifest")

cc_library(
    name = "config",
    srcs = ["config.cc"],
    alwayslink = True,
    deps = [
        "@woof//woof/service:config",
    ],
)

cc_library(
    name = "echo_handler",
    srcs = ["echo_handler.cc"],
    alwayslink = True,
    deps = [
        "//examples/echo/proto:example_service_cc_grpc",
        "//examples/echo/proto:example_service_cc_proto",
        "@woof//woof/co:future",
        "@woof//woof/context:context",
        "@woof//woof/errors:status",
        "@woof//woof/flags",
        "@woof//woof/service:handler",
    ],
)

woof_node(
    config = ":config",
    handlers = [":echo_handler"],
    manifest = manifest,
    service_proto = "//examples/echo/proto:example_service_cc_grpc",
)

cc_test(
    name = "echo_handler_test",
    size = "small",
    srcs = ["echo_handler_test.cc"],
    deps = [
        ":config",
        ":echo_handler",
        "//examples/echo/proto:example_service_cc_grpc",
        "//examples/echo/proto:example_service_cc_proto",
        "//woof/errors:status",
        "//woof/flags",
        "//woof/testing:test_server",
        "@googletest//:gtest_main",
    ],
)
