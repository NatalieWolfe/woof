"""Public Bazel Starlark rules for the woof C++23 coroutine gRPC framework."""

load(
    ":woof_grpc.bzl",
    _WoofGrpcInfo = "WoofGrpcInfo",
    _woof_grpc = "woof_grpc",
)

WoofGrpcInfo = _WoofGrpcInfo
woof_grpc = _woof_grpc
