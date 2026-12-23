"""Bazel Starlark schema and provider for woof service manifests."""

woof_node_type = struct(
    EXECUTABLE = "EXECUTABLE",
    LIBRARY = "LIBRARY",
)

WoofManifestInfo = provider(
    doc = "Provides manifest metadata and generated artifacts for a woof_node.",
    fields = {
        "package": "Canonical Bazel package path.",
        "type": "Node type ('EXECUTABLE' or 'LIBRARY').",
        "service": "Fully qualified proto service name.",
        "dep_packages": "List of dependency node package paths.",
        "declared_flags": "List of declared flag names.",
        "manifest_textproto": "Generated .manifest.textproto File.",
        "manifest_pb": "Generated binary .manifest.pb File.",
    },
)

def woof_manifest(
        package,
        type,
        service,
        dep_packages = [],
        declared_flags = []):
    """Creates a manifest struct for a woof_node target.

    Args:
        package: Canonical Bazel package path (e.g., '//examples/echo/service').
        type: Node type from woof_node_type (EXECUTABLE or LIBRARY).
        service: Fully qualified protobuf service name.
        dep_packages: List of dependency node package paths.
        declared_flags: List of flag names owned by this node.

    Returns:
        A Starlark struct describing the node manifest.
    """
    if not package or not package.startswith("//"):
        fail("woof_manifest package must start with '//': {}".format(package))
    if type not in [woof_node_type.EXECUTABLE, woof_node_type.LIBRARY]:
        fail("woof_manifest invalid node type: {}".format(type))
    if not service:
        fail("woof_manifest service must not be empty.")
    return struct(
        package = package,
        type = type,
        service = service,
        dep_packages = list(dep_packages),
        declared_flags = list(declared_flags),
    )
