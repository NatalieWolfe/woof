load("@rules_cc//cc:defs.bzl", "cc_test")

cc_test(
    name = "echo_integration_test",
    size = "small",
    srcs = ["echo_integration_test.cc"],
    args = ["$(rootpath //examples/echo/server:server)"],
    data = ["//examples/echo/server:server"],
    deps = [
        "//examples/echo/client",
        "//woof/co:event_engine_scheduler",
        "//woof/co:future",
        "//woof/co:sync_wait",
        "//woof/co:when_all",
        "//woof/context:context_container",
        "//woof/context:context_registry",
        "//woof/errors:status",
        "//woof/flags",
        "@googletest//:gtest",
    ],
)
