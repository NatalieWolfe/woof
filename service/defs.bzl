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
load(
    ":woof_server.bzl",
    _WoofServerInfo = "WoofServerInfo",
    _woof_server = "woof_server",
)
load(
    ":woof_service_client.bzl",
    _woof_service_client = "woof_service_client",
)

WoofGrpcInfo = _WoofGrpcInfo
WoofManifestInfo = _WoofManifestInfo
WoofNodeInfo = _WoofNodeInfo
WoofServerInfo = _WoofServerInfo
woof_grpc = _woof_grpc
woof_manifest = _woof_manifest
woof_node = _woof_node
woof_node_type = _woof_node_type
woof_server = _woof_server
woof_service_client = _woof_service_client
