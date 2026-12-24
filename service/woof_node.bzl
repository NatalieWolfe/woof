"""Bazel rule and macro for defining woof service nodes."""

load(
    "@protobuf//bazel/common:proto_common.bzl",
    "proto_common",
)
load(
    "@protobuf//bazel/common:proto_info.bzl",
    "ProtoInfo",
)
load("@rules_cc//cc/common:cc_common.bzl", "cc_common")
load("@rules_cc//cc/common:cc_info.bzl", "CcInfo")
load(":woof_grpc.bzl", "WoofGrpcInfo")
load(":woof_manifest.bzl", "WoofManifestInfo", "woof_node_type")

WoofNodeInfo = provider(
    doc = "Provides service gRPC bindings, header path, manifest, and CcInfo.",
    fields = {
        "manifest": "WoofManifestInfo provider.",
        "service_grpc_cc_info": "CcInfo from service_grpc only.",
        "woof_header_path": "Include path string for the .woof.h header.",
        "cc_info": "Merged CcInfo for gRPC, config, handlers, and deps.",
    },
)

def _escape_textproto_string(value):
    return value.replace("\\", "\\\\").replace('"', '\\"')

def _discover_woof_header_path(label, service_grpc):
    if WoofGrpcInfo in service_grpc:
        return service_grpc[WoofGrpcInfo].woof_header_path
    direct_headers = (
        service_grpc[CcInfo].compilation_context.direct_headers.to_list()
    )
    for hdr in direct_headers:
        if hdr.path.endswith(".woof.h"):
            path = hdr.short_path
            if path.startswith("../"):
                slash = path.find("/", 3)
                if slash != -1:
                    path = path[slash + 1:]
            return path
    fail(
        ("woof_node '{}' service_grpc must provide WoofGrpcInfo or a " +
         ".woof.h header.").format(label),
    )

def _woof_node_impl(ctx):
    expected_package = "//" + ctx.label.package
    if ctx.attr.manifest_package != expected_package:
        fail(
            ("woof_node '{}' manifest.package '{}' does not match package " +
             "'{}'.").format(
                ctx.label,
                ctx.attr.manifest_package,
                expected_package,
            ),
        )
    if not ctx.attr.manifest_service:
        fail("woof_node '{}' manifest.service must not be empty.".format(
            ctx.label,
        ))

    lines = [
        'package: "{}"'.format(
            _escape_textproto_string(ctx.attr.manifest_package),
        ),
        "type: {}".format(ctx.attr.manifest_type),
        'service: "{}"'.format(
            _escape_textproto_string(ctx.attr.manifest_service),
        ),
    ]
    for dep_pkg in ctx.attr.manifest_dep_packages:
        lines.append('dep_packages: "{}"'.format(
            _escape_textproto_string(dep_pkg),
        ))
    for flag_name in ctx.attr.manifest_declared_flags:
        lines.append('declared_flags: "{}"'.format(
            _escape_textproto_string(flag_name),
        ))

    textproto_file = ctx.actions.declare_file(
        ctx.label.name + ".manifest.textproto",
    )
    ctx.actions.write(
        output = textproto_file,
        content = "\n".join(lines) + "\n",
    )

    pb_file = ctx.actions.declare_file(ctx.label.name + ".manifest.pb")
    manifest_proto_info = ctx.attr._manifest_proto[ProtoInfo]
    manifest_proto_import = proto_common.get_import_path(
        manifest_proto_info.direct_sources[0],
    )
    descriptor_sets = manifest_proto_info.transitive_descriptor_sets

    args = ctx.actions.args()
    args.add(ctx.executable._protoc.path)
    args.add_joined(
        descriptor_sets,
        join_with = ":",
        format_joined = "--descriptor_set_in=%s",
    )
    args.add(manifest_proto_import)
    args.add(textproto_file.path)
    args.add(pb_file.path)

    ctx.actions.run_shell(
        command = '"$1" "$2" --encode=woof.Manifest "$3" < "$4" > "$5"',
        arguments = [args],
        inputs = depset([textproto_file], transitive = [descriptor_sets]),
        tools = [ctx.executable._protoc],
        outputs = [pb_file],
        mnemonic = "WoofManifestEncode",
        progress_message = "Encoding woof manifest for %{label}",
    )

    woof_header_path = _discover_woof_header_path(
        ctx.label,
        ctx.attr.service_grpc,
    )
    service_grpc_cc_info = ctx.attr.service_grpc[CcInfo]

    cc_infos = [service_grpc_cc_info]
    if ctx.attr.config:
        cc_infos.append(ctx.attr.config[CcInfo])
    for handler_target in ctx.attr.handlers:
        cc_infos.append(handler_target[CcInfo])
    for dep_target in ctx.attr.deps:
        cc_infos.append(dep_target[CcInfo])
    merged_cc_info = cc_common.merge_cc_infos(cc_infos = cc_infos)

    manifest_info = WoofManifestInfo(
        package = ctx.attr.manifest_package,
        type = ctx.attr.manifest_type,
        service = ctx.attr.manifest_service,
        dep_packages = list(ctx.attr.manifest_dep_packages),
        declared_flags = list(ctx.attr.manifest_declared_flags),
        manifest_textproto = textproto_file,
        manifest_pb = pb_file,
    )

    node_info = WoofNodeInfo(
        manifest = manifest_info,
        service_grpc_cc_info = service_grpc_cc_info,
        woof_header_path = woof_header_path,
        cc_info = merged_cc_info,
    )

    return [
        DefaultInfo(files = depset([textproto_file, pb_file])),
        manifest_info,
        node_info,
        merged_cc_info,
    ]

_woof_node_rule = rule(
    implementation = _woof_node_impl,
    attrs = {
        "manifest_package": attr.string(mandatory = True),
        "manifest_type": attr.string(
            mandatory = True,
            values = [woof_node_type.EXECUTABLE, woof_node_type.LIBRARY],
        ),
        "manifest_service": attr.string(mandatory = True),
        "manifest_dep_packages": attr.string_list(default = []),
        "manifest_declared_flags": attr.string_list(default = []),
        "service_grpc": attr.label(mandatory = True, providers = [CcInfo]),
        "config": attr.label(providers = [CcInfo]),
        "handlers": attr.label_list(default = [], providers = [CcInfo]),
        "deps": attr.label_list(default = [], providers = [CcInfo]),
        "_protoc": attr.label(
            default = Label("@protobuf//:protoc"),
            executable = True,
            cfg = "exec",
        ),
        "_manifest_proto": attr.label(
            default = Label("//service/proto:manifest_proto"),
            providers = [ProtoInfo],
        ),
    },
    provides = [WoofManifestInfo, WoofNodeInfo, CcInfo],
)

def woof_node(
        name = "node",
        manifest = None,
        service_grpc = None,
        config = None,
        handlers = [],
        deps = [],
        visibility = ["//visibility:public"],
        tags = []):
    """Defines a woof service node target with manifest and handler wiring.

    Args:
        name: Target name (defaults to 'node').
        manifest: Manifest struct created by woof_manifest(...).
        service_grpc: woof_grpc target providing generated bindings.
        config: Optional alwayslink cc_library registering woof::config.
        handlers: List of alwayslink cc_library targets registering handlers.
        deps: Additional cc_library dependencies.
        visibility: Bazel target visibility.
        tags: Optional Bazel target tags.
    """
    if manifest == None:
        fail("woof_node '{}' requires manifest attribute.".format(name))
    if service_grpc == None:
        fail("woof_node '{}' requires service_grpc attribute.".format(name))

    _woof_node_rule(
        name = name,
        manifest_package = manifest.package,
        manifest_type = manifest.type,
        manifest_service = manifest.service,
        manifest_dep_packages = manifest.dep_packages,
        manifest_declared_flags = manifest.declared_flags,
        service_grpc = service_grpc,
        config = config,
        handlers = handlers,
        deps = deps,
        tags = tags,
        visibility = visibility,
    )
