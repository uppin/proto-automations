#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "proto_automations/compiler/descriptor_bundle.hpp"
#include "proto_automations/compiler/yaml_io.hpp"
#include "proto_automations/compiler/compile.hpp"

#include "../fixtures/button_descset.h"
#include "../fixtures/sensor_relay_descset.h"

#include "automation_spec.pb.h"
#include <pb_decode.h>

using namespace proto_automations::compiler;

// Decode compiled bytes back to AutomationSpec for assertions
static proto_automations_AutomationSpec decode_spec(const std::vector<uint8_t>& bytes) {
    proto_automations_AutomationSpec s = proto_automations_AutomationSpec_init_zero;
    pb_istream_t stream = pb_istream_from_buffer(bytes.data(), bytes.size());
    REQUIRE(pb_decode(&stream, proto_automations_AutomationSpec_fields, &s));
    return s;
}

// ── Scalar constant disambiguation ───────────────────────────────────────────

TEST_CASE("yaml_compiler_bare_integer_compiles_to_int64_const", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(sensor_relay_descset, sensor_relay_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: DeviceState
    fields:
      - { tag: temperature, kind: double }
root: DeviceState
triggers:
  - when: { gt: [temperature, 42] }
    do: [{ call: noop }]
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);
    // Find the CONST node: must be vInt64 kind
    bool found = false;
    for (pb_size_t i = 0; i < spec.expr_nodes_count; ++i) {
        if (spec.expr_nodes[i].kind == proto_automations_ExprKind_EXPR_KIND_CONST) {
            REQUIRE(spec.expr_nodes[i].const_value.which_kind ==
                    proto_automations_ScalarConst_v_int64_tag);
            REQUIRE(spec.expr_nodes[i].const_value.kind.v_int64 == 42);
            found = true;
        }
    }
    REQUIRE(found);
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

TEST_CASE("yaml_compiler_double_wrapper_compiles_to_double_const", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(sensor_relay_descset, sensor_relay_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: DeviceState
    fields:
      - { tag: temperature, kind: double }
root: DeviceState
triggers:
  - when: { gt: [temperature, { double: 35.0 }] }
    do: [{ call: noop }]
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);
    bool found = false;
    for (pb_size_t i = 0; i < spec.expr_nodes_count; ++i) {
        if (spec.expr_nodes[i].kind == proto_automations_ExprKind_EXPR_KIND_CONST) {
            REQUIRE(spec.expr_nodes[i].const_value.which_kind ==
                    proto_automations_ScalarConst_v_double_tag);
            REQUIRE(spec.expr_nodes[i].const_value.kind.v_double == Catch::Approx(35.0));
            found = true;
        }
    }
    REQUIRE(found);
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

TEST_CASE("yaml_compiler_bool_wrapper_compiles_to_bool_const", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: []
root: ButtonMsg
triggers:
  - when: { eq: [{ bool: true }, { bool: true }] }
    do: [{ call: noop }]
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);
    bool found = false;
    for (pb_size_t i = 0; i < spec.expr_nodes_count; ++i) {
        if (spec.expr_nodes[i].kind == proto_automations_ExprKind_EXPR_KIND_CONST) {
            REQUIRE(spec.expr_nodes[i].const_value.which_kind ==
                    proto_automations_ScalarConst_v_bool_tag);
            found = true;
            break;
        }
    }
    REQUIRE(found);
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

TEST_CASE("yaml_compiler_string_field_name_compiles_to_field_ref", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields:
      - { tag: pressed }
root: ButtonMsg
triggers:
  - when: pressed
    do: [{ call: noop }]
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);
    REQUIRE(spec.expr_nodes_count >= 1);
    REQUIRE(spec.expr_nodes[0].kind == proto_automations_ExprKind_EXPR_KIND_FIELD_REF);
    REQUIRE(spec.expr_nodes[0].field_path_count == 1);
    REQUIRE(spec.expr_nodes[0].field_path[0] == 1); // pressed = tag 1
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

TEST_CASE("yaml_compiler_uint_wrapper_compiles_to_uint64_const", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: []
root: ButtonMsg
triggers:
  - when: { eq: [{ uint: 18446744073709551615 }, { uint: 0 }] }
    do: [{ call: noop }]
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);
    bool found = false;
    for (pb_size_t i = 0; i < spec.expr_nodes_count; ++i) {
        if (spec.expr_nodes[i].kind == proto_automations_ExprKind_EXPR_KIND_CONST &&
            spec.expr_nodes[i].const_value.which_kind ==
                proto_automations_ScalarConst_v_uint64_tag) {
            found = true;
            break;
        }
    }
    REQUIRE(found);
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

// ── Message/field ID resolution from DescriptorBundle ────────────────────────

TEST_CASE("yaml_compiler_message_id_comes_from_msg_id_annotation", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: []
root: ButtonMsg
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);
    REQUIRE(spec.root_msg_id == 1); // (proto_automations.msg_id) = 1 on ButtonMsg
    REQUIRE(spec.messages_count == 1);
    REQUIRE(spec.messages[0].id == 1);
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

TEST_CASE("yaml_compiler_field_tag_comes_from_proto_field_number", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(sensor_relay_descset, sensor_relay_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: DeviceState
    fields:
      - { tag: gpio, kind: uint64 }
root: DeviceState
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);
    REQUIRE(spec.messages_count == 1);
    REQUIRE(spec.messages[0].fields_count == 1);
    REQUIRE(spec.messages[0].fields[0].tag == 40); // gpio = field number 40 in sensor_relay.proto
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

TEST_CASE("yaml_compiler_inline_integer_in_path_bypasses_bundle_lookup", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: []
root: ButtonMsg
strict: false
triggers:
  - when: "17.30"
    do: [{ call: noop }]
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);
    REQUIRE(spec.expr_nodes_count >= 1);
    REQUIRE(spec.expr_nodes[0].field_path_count == 2);
    REQUIRE(spec.expr_nodes[0].field_path[0] == 17);
    REQUIRE(spec.expr_nodes[0].field_path[1] == 30);
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

// ── NAMED_REF vs YAML anchor semantics ───────────────────────────────────────

TEST_CASE("yaml_compiler_ref_keyword_emits_named_ref_node_and_named_expr", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(sensor_relay_descset, sensor_relay_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: DeviceState
    fields:
      - { tag: temperature, kind: double }
root: DeviceState
named:
  big: { gt: [temperature, 100.0] }
triggers:
  - when: { ref: big }
    do: [{ call: noop }]
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);
    REQUIRE(spec.named_exprs_count == 1);
    REQUIRE(std::string(spec.named_exprs[0].name) == "big");
    REQUIRE(spec.triggers_count == 1);
    REQUIRE(spec.expr_nodes[spec.triggers[0].condition_root].kind ==
            proto_automations_ExprKind_EXPR_KIND_NAMED_REF);
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

TEST_CASE("yaml_compiler_multiple_refs_share_single_named_expr", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(sensor_relay_descset, sensor_relay_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: DeviceState
    fields:
      - { tag: temperature, kind: double }
root: DeviceState
named:
  big: { gt: [temperature, 100.0] }
triggers:
  - when: { ref: big }
    do: [{ call: a }]
  - when: { ref: big }
    do: [{ call: b }]
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);
    REQUIRE(spec.named_exprs_count == 1); // single NamedExpr entry
    REQUIRE(spec.triggers_count == 2);
    for (pb_size_t i = 0; i < spec.triggers_count; ++i) {
        REQUIRE(spec.expr_nodes[spec.triggers[i].condition_root].kind ==
                proto_automations_ExprKind_EXPR_KIND_NAMED_REF);
    }
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

// ── strict: false permits external state paths ────────────────────────────────

TEST_CASE("yaml_compiler_strict_false_allows_unregistered_paths", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: []
root: ButtonMsg
strict: false
triggers:
  - when: "17.30"
    do: [{ call: noop }]
)");
    REQUIRE_NOTHROW([&]{ compile(spec_src, bundle); }());
}

TEST_CASE("yaml_compiler_strict_true_rejects_undefined_field_in_root_message", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    // "temprature" is a typo — not declared in ButtonMsg
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields:
      - { tag: pressed }
root: ButtonMsg
triggers:
  - when: { gt: [temprature, { double: 35.0 }] }
    do: [{ call: noop }]
)");
    REQUIRE_THROWS_AS(compile(spec_src, bundle), CompileError);
}

// ── Expr child-count validation ───────────────────────────────────────────────

TEST_CASE("yaml_compiler_cmp_with_one_child_raises_compile_error", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(sensor_relay_descset, sensor_relay_descset_len);
    REQUIRE_THROWS_AS(parse_yaml(R"(
messages:
  - id: DeviceState
    fields: [{ tag: temperature, kind: double }]
root: DeviceState
triggers:
  - when: { gt: [temperature] }
    do: [{ call: noop }]
)"), CompileError);
}

TEST_CASE("yaml_compiler_not_with_two_children_raises_compile_error", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    REQUIRE_THROWS_AS(parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: [{ tag: pressed }, { tag: pressed2, kind: bool }]
root: ButtonMsg
strict: false
triggers:
  - when: { not: [pressed, pressed2] }
    do: [{ call: noop }]
)"), CompileError);
}

TEST_CASE("yaml_compiler_and_with_one_child_raises_compile_error", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    REQUIRE_THROWS_AS(parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: [{ tag: pressed }]
root: ButtonMsg
triggers:
  - when: { and: [pressed] }
    do: [{ call: noop }]
)"), CompileError);
}

// ── Cycle detection in named exprs ────────────────────────────────────────────

TEST_CASE("yaml_compiler_self_referential_named_expr_raises_compile_error", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: []
root: ButtonMsg
named:
  loop: { ref: loop }
triggers:
  - when: { ref: loop }
    do: [{ call: noop }]
)");
    REQUIRE_THROWS_AS(compile(spec_src, bundle), CompileError);
}

TEST_CASE("yaml_compiler_mutually_recursive_named_exprs_raise_compile_error", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: []
root: ButtonMsg
named:
  a: { ref: b }
  b: { ref: a }
triggers:
  - when: { ref: a }
    do: [{ call: noop }]
)");
    REQUIRE_THROWS_AS(compile(spec_src, bundle), CompileError);
}

// ── Held value constraints ────────────────────────────────────────────────────

TEST_CASE("yaml_compiler_held_value_hold_ms_zero_raises_compile_error", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: [{ tag: pressed }, { tag: held, kind: bool }]
root: ButtonMsg
held_values:
  - source: pressed
    output: held
    hold_ms: 0
)");
    REQUIRE_THROWS_AS(compile(spec_src, bundle), CompileError);
}

TEST_CASE("yaml_compiler_held_value_source_equals_output_raises_compile_error", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: [{ tag: pressed }]
root: ButtonMsg
held_values:
  - source: pressed
    output: pressed
    hold_ms: 1000
)");
    REQUIRE_THROWS_AS(compile(spec_src, bundle), CompileError);
}

TEST_CASE("yaml_compiler_duplicate_held_value_output_raises_compile_error", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: [{ tag: pressed, kind: bool }]
root: ButtonMsg
strict: false
held_values:
  - source: pressed
    output: "20"
    hold_ms: 500
  - source: pressed
    output: "20"
    hold_ms: 500
)");
    REQUIRE_THROWS_AS(compile(spec_src, bundle), CompileError);
}

TEST_CASE("yaml_compiler_held_value_path_depth_9_raises_compile_error", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: []
root: ButtonMsg
strict: false
held_values:
  - source: "1.2.3.4.5.6.7.8.9"
    output: "10"
    hold_ms: 500
)");
    REQUIRE_THROWS_AS(compile(spec_src, bundle), CompileError);
}

// ── Reserved 0xFFFE metrics root ─────────────────────────────────────────────

TEST_CASE("yaml_compiler_path_starting_with_0xFFFE_raises_compile_error", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: []
root: ButtonMsg
strict: false
triggers:
  - when: "65534.1"
    do: [{ call: noop }]
)");
    REQUIRE_THROWS_AS(compile(spec_src, bundle), CompileError);
}

// ── Unknown message name raises error ────────────────────────────────────────

TEST_CASE("yaml_compiler_unknown_message_name_raises_compile_error", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: NoSuchMessage
    fields: []
root: NoSuchMessage
)");
    REQUIRE_THROWS_AS(compile(spec_src, bundle), CompileError);
}

TEST_CASE("yaml_compiler_message_without_msg_id_annotation_raises_compile_error",
          "[yaml_compiler]") {
    // button.descset contains google.protobuf.* messages without (proto_automations.msg_id).
    // Referencing one should throw because msg_id is required for referenced messages.
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: FileDescriptorProto
    fields: []
root: FileDescriptorProto
)");
    REQUIRE_THROWS_AS(compile(spec_src, bundle), CompileError);
}

// ── Trigger validations ───────────────────────────────────────────────────────

TEST_CASE("yaml_compiler_trigger_with_fire_level_compiles_correctly", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: [{ tag: pressed }]
root: ButtonMsg
triggers:
  - when: pressed
    fire: level
    do: [{ call: noop }]
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);
    REQUIRE(spec.triggers_count == 1);
    REQUIRE(spec.triggers[0].fire_mode == proto_automations_FireMode_FIRE_MODE_LEVEL);
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

TEST_CASE("yaml_compiler_min_interval_ms_preserved", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(sensor_relay_descset, sensor_relay_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: DeviceState
    fields: [{ tag: temperature, kind: double }]
root: DeviceState
triggers:
  - when: temperature
    fire: level
    min_interval_ms: 60000
    do: [{ call: noop }]
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);
    REQUIRE(spec.triggers[0].min_interval_ms == 60000);
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

// ── Action types ──────────────────────────────────────────────────────────────

TEST_CASE("yaml_compiler_call_action_with_multiple_args_compiles", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: [{ tag: pressed }]
root: ButtonMsg
triggers:
  - when: pressed
    do:
      - call: my_handler
        args: [{ bool: true }, { int: -5 }, { uint: 255 }, { double: 3.14 }]
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);
    REQUIRE(spec.triggers[0].actions_count == 1);
    REQUIRE(spec.triggers[0].actions[0].which_kind ==
            proto_automations_Action_call_handler_tag);
    REQUIRE(spec.triggers[0].actions[0].kind.call_handler.args_count == 4);
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

TEST_CASE("yaml_compiler_set_state_action_compiles", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: [{ tag: pressed }]
root: ButtonMsg
triggers:
  - when: pressed
    do:
      - set:
          path: pressed
          value: { not: pressed }
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);
    REQUIRE(spec.triggers[0].actions[0].which_kind ==
            proto_automations_Action_set_state_tag);
    REQUIRE(spec.triggers[0].actions[0].kind.set_state.path_count == 1);
    REQUIRE(spec.triggers[0].actions[0].kind.set_state.path[0] == 1);
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

// ── Spec with no triggers is valid ───────────────────────────────────────────

TEST_CASE("yaml_compiler_spec_with_no_triggers_is_valid", "[yaml_compiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    fields: [{ tag: pressed }]
root: ButtonMsg
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);
    REQUIRE(spec.triggers_count == 0);
    REQUIRE(spec.held_values_count == 0);
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}
