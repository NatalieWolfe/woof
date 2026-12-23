"""Analysis-time tests for woof_server validation rules."""

load("@bazel_skylib//lib:unittest.bzl", "analysistest", "asserts")
load(
    "//service:defs.bzl",
    "WoofServerInfo",
    "woof_manifest",
    "woof_node",
    "woof_node_type",
    "woof_server",
)

def _flag_conflict_test_impl(ctx):
    env = analysistest.begin(ctx)
    asserts.expect_failure(env, "Conflicting declared flag 'shared_flag'")
    return analysistest.end(env)

_flag_conflict_test = analysistest.make(
    _flag_conflict_test_impl,
    expect_failure = True,
)

def _duplicate_service_test_impl(ctx):
    env = analysistest.begin(ctx)
    asserts.expect_failure(
        env,
        "Duplicate service 'woof.service.tests.TestService'",
    )
    return analysistest.end(env)

_duplicate_service_test = analysistest.make(
    _duplicate_service_test_impl,
    expect_failure = True,
)

def _server_info_test_impl(ctx):
    env = analysistest.begin(ctx)
    target = analysistest.target_under_test(env)
    info = target[WoofServerInfo]
    asserts.equals(env, "service-tests", info.hostname)
    asserts.equals(env, 50051, info.port)
    asserts.equals(env, ["woof.service.tests.TestService"], info.services)
    return analysistest.end(env)

_server_info_test = analysistest.make(_server_info_test_impl)

def woof_server_analysis_test_suite(name):
    """Instantiates negative and positive analysis tests for woof_server."""
    manifest_a = woof_manifest(
        package = "//service/tests",
        type = woof_node_type.EXECUTABLE,
        service = "woof.service.tests.ServiceA",
        declared_flags = ["shared_flag"],
    )
    manifest_b = woof_manifest(
        package = "//service/tests",
        type = woof_node_type.EXECUTABLE,
        service = "woof.service.tests.ServiceB",
        declared_flags = ["shared_flag"],
    )
    manifest_dup = woof_manifest(
        package = "//service/tests",
        type = woof_node_type.EXECUTABLE,
        service = "woof.service.tests.TestService",
        declared_flags = ["other_flag"],
    )

    woof_node(
        name = "_analysis_node_a",
        manifest = manifest_a,
        service_proto = ":test_service_cc_grpc",
        tags = ["manual"],
    )
    woof_node(
        name = "_analysis_node_b",
        manifest = manifest_b,
        service_proto = ":test_service_cc_grpc",
        tags = ["manual"],
    )
    woof_node(
        name = "_analysis_node_dup",
        manifest = manifest_dup,
        service_proto = ":test_service_cc_grpc",
        tags = ["manual"],
    )

    woof_server(
        name = "_analysis_flag_conflict_server",
        services = [":_analysis_node_a", ":_analysis_node_b"],
        tags = ["manual"],
    )
    woof_server(
        name = "_analysis_dup_service_server",
        services = [":node", ":_analysis_node_dup"],
        tags = ["manual"],
    )

    _flag_conflict_test(
        name = "woof_server_flag_conflict_analysis_test",
        target_under_test = ":_analysis_flag_conflict_server",
    )
    _duplicate_service_test(
        name = "woof_server_duplicate_service_analysis_test",
        target_under_test = ":_analysis_dup_service_server",
    )
    _server_info_test(
        name = "woof_server_info_analysis_test",
        target_under_test = ":test_server_bin",
    )

    native.test_suite(
        name = name,
        tests = [
            ":woof_server_flag_conflict_analysis_test",
            ":woof_server_duplicate_service_analysis_test",
            ":woof_server_info_analysis_test",
        ],
    )
