load("//service:defs.bzl", "woof_manifest", "woof_node_type")

manifest = woof_manifest(
    package = "//service/tests",
    type = woof_node_type.EXECUTABLE,
    service = "woof.service.tests.TestService",
    dep_packages = [],
    declared_flags = ["test_prefix"],
)
