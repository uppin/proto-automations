"""Descriptor sets for proto_automations_compile."""

load("@protobuf//bazel/common:proto_info.bzl", "ProtoInfo")

def _descriptor_set_impl(ctx):
    sets = ctx.attr.proto[ProtoInfo].transitive_descriptor_sets
    out = ctx.actions.declare_file(ctx.label.name + ".descset")
    args = ctx.actions.args()
    args.add_joined(sets, join_with = ":", format_joined = "--descriptor_set_in=%s")
    args.add("--include_imports")
    args.add(out, format = "--descriptor_set_out=%s")
    args.add_all(ctx.attr.files)
    ctx.actions.run(
        executable = ctx.toolchains["@protobuf//bazel/private:proto_toolchain_type"].proto.proto_compiler,
        arguments = [args],
        inputs = sets,
        outputs = [out],
        mnemonic = "ProtoAutomationsDescSet",
    )
    return [DefaultInfo(files = depset([out]))]

proto_automations_descriptor_set = rule(
    implementation = _descriptor_set_impl,
    attrs = {
        "proto": attr.label(providers = [ProtoInfo], mandatory = True),
        # The .proto files of `proto` as they are imported, e.g. "spec.proto".
        "files": attr.string_list(mandatory = True),
    },
    toolchains = ["@protobuf//bazel/private:proto_toolchain_type"],
    doc = "A FileDescriptorSet with all imports of `proto`, the --descriptor-set input of proto_automations_compile.",
)
