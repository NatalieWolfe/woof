load("@protobuf//bazel:cc_proto_library.bzl", "cc_proto_library")
load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")
load("@rules_proto//proto:defs.bzl", "proto_library")
load("@rules_shell//shell:sh_test.bzl", "sh_test")
load("//service:defs.bzl", "woof_grpc", "woof_node")
load(":manifest.bzl", "manifest")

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

genrule(
    name = "woof_node_test_script",
    srcs = ["woof_node_test.sh"],
    outs = ["woof_node_test_exec.sh"],
    cmd = "cp $< $@ && chmod +x $@",
    executable = True,
)

sh_test(
    name = "woof_node_test",
    size = "small",
    srcs = [":woof_node_test_script"],
    args = ["$(rootpaths :node)"],
    data = [":node"],
)
