"""Bazel Starlark rules for the woof C++23 coroutine gRPC framework."""

load("@grpc//bazel:cc_grpc_library.bzl", "cc_grpc_library")
load(
    "@protobuf//bazel/common:proto_common.bzl",
    "proto_common",
)
load(
    "@protobuf//bazel/common:proto_info.bzl",
    "ProtoInfo",
)
load("@rules_cc//cc:defs.bzl", "cc_library")
load("@rules_cc//cc/common:cc_info.bzl", "CcInfo")
load("@rules_proto//proto:defs.bzl", "proto_library")
load("@protobuf//bazel:cc_proto_library.bzl", "cc_proto_library")

WoofGrpcInfo = provider(
    doc = "Provides generated .woof.h header metadata for woof_grpc targets.",
    fields = {
        "woof_header": "Generated .woof.h File.",
        "woof_header_path": "Include path string for the .woof.h header.",
        "proto_srcs": "Depset of direct proto source Files.",
    },
)

def _strip_proto_extension(path):
    if not path.endswith(".proto"):
        fail("Expected '.proto' extension on proto file path: {}".format(path))
    return path[:-len(".proto")]

def _relative_to_package(import_path, package):
    if not package:
        return import_path
    prefix = package + "/"
    if import_path.startswith(prefix):
        return import_path[len(prefix):]
    fail(
        "Proto import path '{}' does not lie under package '{}'.".format(
            import_path,
            package,
        ),
    )

def _woof_protoc_gen_impl(ctx):
    proto_files = []
    descriptor_sets = []
    for src in ctx.attr.srcs:
        proto_info = src[ProtoInfo]
        proto_files.extend(proto_info.direct_sources)
        descriptor_sets.append(proto_info.transitive_descriptor_sets)

    if not proto_files:
        fail("woof_grpc requires at least one direct .proto source in srcs.")

    merged_descriptors = depset(transitive = descriptor_sets)

    header_files = []
    cc_files = []
    import_paths = []
    header_import_paths = []

    for proto in proto_files:
        import_path = proto_common.get_import_path(proto)
        base_import = _strip_proto_extension(import_path)
        rel_base = _relative_to_package(base_import, ctx.label.package)

        out_h = ctx.actions.declare_file(rel_base + ".woof.h")
        out_cc = ctx.actions.declare_file(rel_base + ".woof.cc")
        header_files.append(out_h)
        cc_files.append(out_cc)
        import_paths.append(import_path)
        header_import_paths.append(base_import + ".woof.h")

    out_dir = header_files[0].root.path
    if ctx.label.workspace_root:
        out_dir = out_dir + "/" + ctx.label.workspace_root

    args = ctx.actions.args()
    args.add("--plugin=protoc-gen-woof=" + ctx.executable._plugin.path)
    args.add("--woof_out=" + out_dir)
    args.add_joined(
        merged_descriptors,
        join_with = ":",
        format_joined = "--descriptor_set_in=%s",
    )
    args.add_all(import_paths)

    all_outputs = header_files + cc_files
    ctx.actions.run(
        executable = ctx.executable._protoc,
        arguments = [args],
        inputs = merged_descriptors,
        tools = [ctx.executable._plugin],
        outputs = all_outputs,
        mnemonic = "WoofProtocGen",
        progress_message = "Generating woof C++ bindings for %{label}",
    )

    return [
        DefaultInfo(files = depset(all_outputs)),
        OutputGroupInfo(
            headers = depset(header_files),
            sources = depset(cc_files),
        ),
        WoofGrpcInfo(
            woof_header = header_files[0],
            woof_header_path = header_import_paths[0],
            proto_srcs = depset(proto_files),
        ),
    ]

_woof_protoc_gen = rule(
    implementation = _woof_protoc_gen_impl,
    attrs = {
        "srcs": attr.label_list(
            mandatory = True,
            allow_empty = False,
            providers = [ProtoInfo],
        ),
        "_protoc": attr.label(
            default = Label("@protobuf//:protoc"),
            executable = True,
            cfg = "exec",
        ),
        "_plugin": attr.label(
            default = Label("//service/protoc:protoc_gen_woof"),
            executable = True,
            cfg = "exec",
        ),
    },
)

def _woof_grpc_wrapper_impl(ctx):
    lib_default = ctx.attr.lib[DefaultInfo]
    return [
        DefaultInfo(
            files = lib_default.files,
            runfiles = lib_default.default_runfiles,
        ),
        ctx.attr.lib[CcInfo],
        ctx.attr.codegen[WoofGrpcInfo],
    ]

_woof_grpc_wrapper = rule(
    implementation = _woof_grpc_wrapper_impl,
    attrs = {
        "lib": attr.label(mandatory = True, providers = [CcInfo]),
        "codegen": attr.label(mandatory = True, providers = [WoofGrpcInfo]),
    },
    provides = [CcInfo, WoofGrpcInfo],
)

def woof_grpc(name, srcs, deps = [], grpc_only = True, visibility = None):
    """Generates gRPC-isolated woof C++23 service and client bindings.

    Args:
        name: Name of the generated library target.
        srcs: List containing the proto_library target (or .proto files when
            grpc_only is False).
        deps: List containing the corresponding cc_proto_library target(s).
        grpc_only: If True (default), expects proto_library in srcs and
            cc_proto_library in deps.
        visibility: Bazel target visibility.
    """
    if not srcs:
        fail("woof_grpc '{}' requires non-empty srcs.".format(name))

    proto_srcs = srcs
    cc_proto_deps = deps
    if not grpc_only:
        proto_name = "_" + name + "_proto"
        cc_proto_name = "_" + name + "_cc_proto"
        proto_library(
            name = proto_name,
            srcs = srcs,
            visibility = ["//visibility:private"],
        )
        cc_proto_library(
            name = cc_proto_name,
            deps = [":" + proto_name],
            visibility = ["//visibility:private"],
        )
        proto_srcs = [":" + proto_name]
        cc_proto_deps = [":" + cc_proto_name]

    raw_grpc_name = "_" + name + "_raw_grpc"
    cc_grpc_library(
        name = raw_grpc_name,
        srcs = proto_srcs,
        deps = cc_proto_deps,
        grpc_only = True,
        visibility = ["//visibility:private"],
    )

    codegen_name = "_" + name + "_woof_codegen"
    _woof_protoc_gen(
        name = codegen_name,
        srcs = proto_srcs,
        visibility = ["//visibility:private"],
    )

    hdrs_name = "_" + name + "_woof_hdrs"
    native.filegroup(
        name = hdrs_name,
        srcs = [":" + codegen_name],
        output_group = "headers",
        visibility = ["//visibility:private"],
    )

    srcs_name = "_" + name + "_woof_srcs"
    native.filegroup(
        name = srcs_name,
        srcs = [":" + codegen_name],
        output_group = "sources",
        visibility = ["//visibility:private"],
    )

    lib_name = "_" + name + "_lib"
    cc_library(
        name = lib_name,
        srcs = [":" + srcs_name],
        hdrs = [":" + hdrs_name],
        alwayslink = True,
        implementation_deps = [
            ":" + raw_grpc_name,
            Label("//woof/context:context_registry"),
            Label("//woof/service:cancellation"),
            Label("//woof/service:credentials_provider"),
            Label("//woof/service:grpc_bridge"),
            Label("@grpc//:grpc++"),
        ],
        visibility = ["//visibility:private"],
        deps = cc_proto_deps + [
            Label("//woof/co:future"),
            Label("//woof/context:context"),
            Label("//woof/service:call_options"),
            Label("//woof/service:handler"),
        ],
    )

    _woof_grpc_wrapper(
        name = name,
        codegen = ":" + codegen_name,
        lib = ":" + lib_name,
        visibility = visibility,
    )
