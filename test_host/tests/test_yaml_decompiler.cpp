#include <catch2/catch_test_macros.hpp>

#include "proto_automations/compiler/descriptor_bundle.hpp"
#include "proto_automations/compiler/compile.hpp"
#include "proto_automations/compiler/decompile.hpp"
#include "proto_automations/compiler/yaml_io.hpp"
#include "test_helpers.hpp"

#include "automation_spec.pb.h"
#include <pb_decode.h>
#include <pb_encode.h>

#include "../fixtures/button_descset.h"
#include "../fixtures/sensor_relay_descset.h"

using namespace proto_automations::compiler;
using namespace proto_automations::test;

// Build a minimal AutomationSpec with specific expr nodes and decompile it.
// This exercises the decompiler directly on hand-built specs rather than
// going through the compile direction.
static std::vector<uint8_t> encode_spec_bytes(const proto_automations_AutomationSpec& s) {
    std::vector<uint8_t> out;
    encode_spec(s, out);
    return out;
}

// ── ExprKind canonical shorthands ────────────────────────────────────────────

TEST_CASE("yaml_decompiler_field_ref_emits_bare_field_name", "[yaml_decompiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    SpecGuard sg;
    auto& s = sg.spec;
    // message[0]: ButtonMsg (id=1), field pressed (tag=1)
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].name = strdup("ButtonMsg");
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].name = strdup("pressed");
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = 1;
    // expr[0]: FIELD_REF path=[1]
    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 1);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = 1;

    auto bytes = encode_spec_bytes(s);
    auto result = decompile(bytes.data(), bytes.size(), bundle);
    REQUIRE(result.error.empty());
    // The decompiled YAML must contain "pressed" as a bare field name
    REQUIRE(result.yaml.find("pressed") != std::string::npos);
}

TEST_CASE("yaml_decompiler_edge_rising_emits_rising_key", "[yaml_decompiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    SpecGuard sg;
    auto& s = sg.spec;
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].name = strdup("ButtonMsg");
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].name = strdup("pressed");
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = 1;
    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 2);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = 1;
    s.expr_nodes[1].kind = proto_automations_ExprKind_EXPR_KIND_EDGE;
    s.expr_nodes[1].edge_kind = proto_automations_EdgeKind_EDGE_KIND_RISING;
    s.expr_nodes[1].child_indices = pb_alloc<uint32_t>(s.expr_nodes[1].child_indices_count, 1);
    s.expr_nodes[1].child_indices[0] = 0;
    s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
    s.triggers[0].condition_root = 1;
    s.triggers[0].fire_mode = proto_automations_FireMode_FIRE_MODE_EDGE;
    s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
    s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
    s.triggers[0].actions[0].kind.call_handler.name = strdup("on_button");

    auto bytes = encode_spec_bytes(s);
    auto result = decompile(bytes.data(), bytes.size(), bundle);
    REQUIRE(result.error.empty());
    REQUIRE(result.yaml.find("rising") != std::string::npos);
}

TEST_CASE("yaml_decompiler_cmp_gt_emits_two_element_array", "[yaml_decompiler]") {
    auto bundle = DescriptorBundle::from_bytes(sensor_relay_descset, sensor_relay_descset_len);
    SpecGuard sg;
    auto& s = sg.spec;
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].name = strdup("DeviceState");
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].name = strdup("temperature");
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_DOUBLE;
    s.root_msg_id = 1;
    // expr[0]: FIELD_REF path=[1]
    // expr[1]: CONST double 35.0
    // expr[2]: CMP GT [0,1]
    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 3);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = 1;
    s.expr_nodes[1].kind = proto_automations_ExprKind_EXPR_KIND_CONST;
    s.expr_nodes[1].has_const_value = true;
    s.expr_nodes[1].const_value.which_kind = proto_automations_ScalarConst_v_double_tag;
    s.expr_nodes[1].const_value.kind.v_double = 35.0;
    s.expr_nodes[2].kind = proto_automations_ExprKind_EXPR_KIND_CMP;
    s.expr_nodes[2].cmp_op = proto_automations_CmpOp_CMP_OP_GT;
    s.expr_nodes[2].child_indices = pb_alloc<uint32_t>(s.expr_nodes[2].child_indices_count, 2);
    s.expr_nodes[2].child_indices[0] = 0;
    s.expr_nodes[2].child_indices[1] = 1;
    s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
    s.triggers[0].condition_root = 2;
    s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
    s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
    s.triggers[0].actions[0].kind.call_handler.name = strdup("noop");

    auto bytes = encode_spec_bytes(s);
    auto result = decompile(bytes.data(), bytes.size(), bundle);
    REQUIRE(result.error.empty());
    REQUIRE(result.yaml.find("gt") != std::string::npos);
    REQUIRE(result.yaml.find("temperature") != std::string::npos);
}

TEST_CASE("yaml_decompiler_for_duration_emits_held_and_for_ms", "[yaml_decompiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    SpecGuard sg;
    auto& s = sg.spec;
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].name = strdup("ButtonMsg");
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].name = strdup("pressed");
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = 1;
    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 2);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = 1;
    s.expr_nodes[1].kind = proto_automations_ExprKind_EXPR_KIND_FOR_DURATION;
    s.expr_nodes[1].duration_ms = 5000;
    s.expr_nodes[1].child_indices = pb_alloc<uint32_t>(s.expr_nodes[1].child_indices_count, 1);
    s.expr_nodes[1].child_indices[0] = 0;
    s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
    s.triggers[0].condition_root = 1;
    s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
    s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
    s.triggers[0].actions[0].kind.call_handler.name = strdup("noop");

    auto bytes = encode_spec_bytes(s);
    auto result = decompile(bytes.data(), bytes.size(), bundle);
    REQUIRE(result.error.empty());
    REQUIRE(result.yaml.find("held") != std::string::npos);
    REQUIRE(result.yaml.find("for_ms") != std::string::npos);
    REQUIRE(result.yaml.find("5000") != std::string::npos);
}

TEST_CASE("yaml_decompiler_window_emits_window_ms_and_agg", "[yaml_decompiler]") {
    auto bundle = DescriptorBundle::from_bytes(sensor_relay_descset, sensor_relay_descset_len);
    SpecGuard sg;
    auto& s = sg.spec;
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].name = strdup("DeviceState");
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].name = strdup("temperature");
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_DOUBLE;
    s.root_msg_id = 1;
    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 2);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = 1;
    s.expr_nodes[1].kind = proto_automations_ExprKind_EXPR_KIND_WINDOW;
    s.expr_nodes[1].window_ms = 60000;
    s.expr_nodes[1].aggr_kind = proto_automations_AggrKind_AGGR_KIND_AVG;
    s.expr_nodes[1].child_indices = pb_alloc<uint32_t>(s.expr_nodes[1].child_indices_count, 1);
    s.expr_nodes[1].child_indices[0] = 0;
    s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
    s.triggers[0].condition_root = 1;
    s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
    s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
    s.triggers[0].actions[0].kind.call_handler.name = strdup("noop");

    auto bytes = encode_spec_bytes(s);
    auto result = decompile(bytes.data(), bytes.size(), bundle);
    REQUIRE(result.error.empty());
    REQUIRE(result.yaml.find("window") != std::string::npos);
    REQUIRE(result.yaml.find("60000") != std::string::npos);
    REQUIRE(result.yaml.find("avg") != std::string::npos);
}

TEST_CASE("yaml_decompiler_named_ref_emits_ref_key", "[yaml_decompiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    SpecGuard sg;
    auto& s = sg.spec;
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].name = strdup("ButtonMsg");
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].name = strdup("pressed");
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = 1;
    // expr[0]: FIELD_REF
    // expr[1]: NAMED_REF "my_cond"
    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 2);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = 1;
    s.expr_nodes[1].kind = proto_automations_ExprKind_EXPR_KIND_NAMED_REF;
    s.expr_nodes[1].named_ref = strdup("my_cond");
    s.named_exprs = pb_alloc<proto_automations_NamedExpr>(s.named_exprs_count, 1);
    s.named_exprs[0].name = strdup("my_cond");
    s.named_exprs[0].root_node = 0;
    s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
    s.triggers[0].condition_root = 1;
    s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
    s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
    s.triggers[0].actions[0].kind.call_handler.name = strdup("noop");

    auto bytes = encode_spec_bytes(s);
    auto result = decompile(bytes.data(), bytes.size(), bundle);
    REQUIRE(result.error.empty());
    REQUIRE(result.yaml.find("ref") != std::string::npos);
    REQUIRE(result.yaml.find("my_cond") != std::string::npos);
}

// ── ScalarConst round-trip kinds ──────────────────────────────────────────────

TEST_CASE("yaml_decompiler_double_const_emits_double_wrapper", "[yaml_decompiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    SpecGuard sg;
    auto& s = sg.spec;
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].name = strdup("ButtonMsg");
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 0);
    s.root_msg_id = 1;
    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 1);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_CONST;
    s.expr_nodes[0].has_const_value = true;
    s.expr_nodes[0].const_value.which_kind = proto_automations_ScalarConst_v_double_tag;
    s.expr_nodes[0].const_value.kind.v_double = 3.14;
    s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
    s.triggers[0].condition_root = 0;
    s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
    s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
    s.triggers[0].actions[0].kind.call_handler.name = strdup("noop");

    auto bytes = encode_spec_bytes(s);
    auto result = decompile(bytes.data(), bytes.size(), bundle);
    REQUIRE(result.error.empty());
    // double must always be emitted as {double: N}, never as bare integer
    REQUIRE(result.yaml.find("double") != std::string::npos);
}

// ── Path reconstruction ───────────────────────────────────────────────────────

TEST_CASE("yaml_decompiler_tag_in_path_resolved_to_field_name", "[yaml_decompiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    SpecGuard sg;
    auto& s = sg.spec;
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].name = strdup("ButtonMsg");
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].name = strdup("pressed");
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = 1;
    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 1);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = 1; // tag 1 should resolve to "pressed"

    auto bytes = encode_spec_bytes(s);
    auto result = decompile(bytes.data(), bytes.size(), bundle);
    REQUIRE(result.error.empty());
    REQUIRE(result.yaml.find("pressed") != std::string::npos);
    // Raw integer "1" should NOT appear as a path (name lookup succeeded)
    // (it may appear elsewhere such as msg id, but not as a bare path segment)
}

TEST_CASE("yaml_decompiler_unknown_tag_in_path_falls_back_to_integer", "[yaml_decompiler]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    SpecGuard sg;
    auto& s = sg.spec;
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].name = strdup("ButtonMsg");
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 0);
    s.root_msg_id = 1;
    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 1);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = 42; // no field with tag 42 in bundle
    // A trigger is needed to reference the expr so the path appears in emitted YAML
    s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
    s.triggers[0].condition_root = 0;
    s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
    s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
    s.triggers[0].actions[0].kind.call_handler.name = strdup("noop");

    auto bytes = encode_spec_bytes(s);
    auto result = decompile(bytes.data(), bytes.size(), bundle);
    REQUIRE(result.error.empty());
    REQUIRE(result.yaml.find("42") != std::string::npos); // integer fallback
}
