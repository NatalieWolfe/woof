load("@rules_shell//shell:sh_test.bzl", "sh_test")
load("@woof//service:defs.bzl", "woof_server")

woof_server(
    services = ["//examples/echo/service:node"],
)

genrule(
    name = "server_smoke_test_script",
    srcs = ["server_smoke_test.sh"],
    outs = ["server_smoke_test_exec.sh"],
    cmd = "cp $< $@ && chmod +x $@",
    executable = True,
)

sh_test(
    name = "server_smoke_test",
    size = "small",
    srcs = [":server_smoke_test_script"],
    args = ["$(rootpath :server)"],
    data = [":server"],
)
