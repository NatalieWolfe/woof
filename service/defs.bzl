"""Public Bazel Starlark rules for the woof C++23 coroutine gRPC framework."""

load(
    ":woof_grpc.bzl",
    _WoofGrpcInfo = "WoofGrpcInfo",
    _woof_grpc = "woof_grpc",
)
load(
    ":woof_manifest.bzl",
    _WoofManifestInfo = "WoofManifestInfo",
    _woof_manifest = "woof_manifest",
    _woof_node_type = "woof_node_type",
)
load(
    ":woof_node.bzl",
    _WoofNodeInfo = "WoofNodeInfo",
    _woof_node = "woof_node",
)

WoofGrpcInfo = _WoofGrpcInfo
WoofManifestInfo = _WoofManifestInfo
WoofNodeInfo = _WoofNodeInfo
woof_grpc = _woof_grpc
woof_manifest = _woof_manifest
woof_node = _woof_node
woof_node_type = _woof_node_type
