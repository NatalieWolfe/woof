load("@rules_shell//shell:sh_test.bzl", "sh_test")
load("@woof//service:defs.bzl", "woof_server")

woof_server(
    services = ["//examples/echo/service:node"],
)

sh_test(
    name = "server_smoke_test",
    size = "small",
    srcs = ["server_smoke_test.sh"],
    args = ["$(rootpath :server)"],
    data = [":server"],
)
