# Root package build file.

load("@rules_shell//shell:sh_test.bzl", "sh_test")

sh_test(
    name = "foundation_smoke_test",
    size = "small",
    srcs = ["foundation_smoke_test.sh"],
    data = [
        ".bazelversion",
        "MODULE.bazel",
    ],
)
