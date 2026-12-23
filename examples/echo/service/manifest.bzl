load("@woof//service:defs.bzl", "woof_manifest", "woof_node_type")

manifest = woof_manifest(
    package = "//examples/echo/service",
    type = woof_node_type.EXECUTABLE,
    service = "woof.example.ExampleService",
    dep_packages = [],
    declared_flags = ["out_prefix"],
)
