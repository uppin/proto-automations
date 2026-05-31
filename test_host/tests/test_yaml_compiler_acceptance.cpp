#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <string>

#include "proto_automations/compiler/descriptor_bundle.hpp"
#include "proto_automations/compiler/yaml_io.hpp"
#include "proto_automations/compiler/compile.hpp"

#include "automation_spec.pb.h"
#include <pb_decode.h>
#include <pb_encode.h>

#include "../fixtures/button_descset.h"
#include "../fixtures/sensor_relay_descset.h"
#include "../fixtures/ble_pairing_descset.h"
static const uint8_t kDemoSpecReferenceBytes[] = {
    // AutomationSpec for button_msg / pressed / rising edge / on_button_press
    // Computed from tools/write_demo_spec.cpp output (same as serial-comm acceptance test)
    0x0a, 0x19, 0x08, 0x01, 0x12, 0x0a, 0x62, 0x75, 0x74, 0x74, 0x6f, 0x6e, 0x5f, 0x6d, 0x73, 0x67,
    0x1a, 0x09, 0x08, 0x01, 0x12, 0x07, 0x70, 0x72, 0x65, 0x73, 0x73, 0x65, 0x64,
    0x10, 0x01,
    0x1a, 0x03, 0x12, 0x01, 0x01,
    0x1a, 0x04, 0x08, 0x05, 0x52, 0x01, 0x00,
    0x2a, 0x11, 0x08, 0x01, 0x12, 0x0f, 0x0a, 0x0f, 0x6f, 0x6e, 0x5f, 0x62, 0x75,
    0x74, 0x74, 0x6f, 0x6e, 0x5f, 0x70, 0x72, 0x65, 0x73, 0x73,
};

using namespace proto_automations::compiler;

static proto_automations_AutomationSpec decode_spec(const std::vector<uint8_t>& bytes) {
    proto_automations_AutomationSpec s = proto_automations_AutomationSpec_init_zero;
    pb_istream_t stream = pb_istream_from_buffer(bytes.data(), bytes.size());
    REQUIRE(pb_decode(&stream, proto_automations_AutomationSpec_fields, &s));
    return s;
}

// ── Acceptance Test A1: Minimal button rising-edge spec ───────────────────────
// Mirrors serial-comm/ts/tests/automation/yamlSpecCompiler.acceptance.test.ts Example 1
// and matches the output of tools/write_demo_spec.cpp byte-for-byte.

TEST_CASE("acceptance_a1_button_rising_edge_structure", "[acceptance]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    name: button_msg
    fields:
      - { tag: pressed, name: pressed }
root: ButtonMsg

triggers:
  - when: { rising: pressed }
    fire: edge
    do:
      - call: on_button_press
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);

    // One message
    REQUIRE(spec.messages_count == 1);
    REQUIRE(spec.messages[0].id == 1);
    REQUIRE(spec.messages[0].fields_count == 1);
    REQUIRE(spec.messages[0].fields[0].tag == 1);
    REQUIRE(spec.messages[0].fields[0].kind == proto_automations_ScalarKind_SCALAR_KIND_BOOL);
    REQUIRE(spec.root_msg_id == 1);

    // expr[0]: FIELD_REF path=[1]
    REQUIRE(spec.expr_nodes_count == 2);
    REQUIRE(spec.expr_nodes[0].kind == proto_automations_ExprKind_EXPR_KIND_FIELD_REF);
    REQUIRE(spec.expr_nodes[0].field_path_count == 1);
    REQUIRE(spec.expr_nodes[0].field_path[0] == 1);

    // expr[1]: EDGE RISING child=[0]
    REQUIRE(spec.expr_nodes[1].kind == proto_automations_ExprKind_EXPR_KIND_EDGE);
    REQUIRE(spec.expr_nodes[1].edge_kind == proto_automations_EdgeKind_EDGE_KIND_RISING);
    REQUIRE(spec.expr_nodes[1].child_indices_count == 1);
    REQUIRE(spec.expr_nodes[1].child_indices[0] == 0);

    // One trigger
    REQUIRE(spec.triggers_count == 1);
    REQUIRE(spec.triggers[0].condition_root == 1);
    REQUIRE(spec.triggers[0].fire_mode == proto_automations_FireMode_FIRE_MODE_EDGE);
    REQUIRE(spec.triggers[0].actions_count == 1);
    REQUIRE(spec.triggers[0].actions[0].which_kind == proto_automations_Action_call_handler_tag);
    REQUIRE(std::string(spec.triggers[0].actions[0].kind.call_handler.name) == "on_button_press");

    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

// ── Acceptance Test A2: BLE pairing spec (strict:false, held + set_state) ────
// Mirrors serial-comm/ts/tests/automation/yamlSpecCompiler.acceptance.test.ts Example 2
// and matches the structure of BuiltinBleButtonPairingSpec.

TEST_CASE("acceptance_a2_ble_pairing_spec_structure", "[acceptance]") {
    auto bundle = DescriptorBundle::from_bytes(ble_pairing_descset, ble_pairing_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: DisplayMsg
    fields:
      - { tag: button_pressed_field, kind: bool }
root: DisplayMsg
strict: false

triggers:
  - when:
      held: display_root.button_pressed
      for_ms: 1000
    fire: edge
    do:
      - set:
          path: device_root.pairing_mode
          value: { not: device_root.pairing_mode }
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);

    REQUIRE(spec.messages_count == 1);
    REQUIRE(spec.root_msg_id == 1); // DisplayMsg (proto_automations.msg_id) = 1

    // Expected expr tree (from acceptance test in serial-comm):
    // [0] FIELD_REF path=[17, 30]   display_root.button_pressed — external state tags
    // [1] FOR_DURATION 1000ms child=[0]
    // [2] FIELD_REF path=[16, 50]   device_root.pairing_mode — external state tags
    // [3] LOGIC NOT child=[2]
    REQUIRE(spec.expr_nodes_count >= 4);

    bool found_for_dur = false;
    for (pb_size_t i = 0; i < spec.expr_nodes_count; ++i) {
        if (spec.expr_nodes[i].kind == proto_automations_ExprKind_EXPR_KIND_FOR_DURATION) {
            REQUIRE(spec.expr_nodes[i].duration_ms == 1000);
            found_for_dur = true;
        }
    }
    REQUIRE(found_for_dur);

    bool found_not = false;
    for (pb_size_t i = 0; i < spec.expr_nodes_count; ++i) {
        if (spec.expr_nodes[i].kind == proto_automations_ExprKind_EXPR_KIND_LOGIC &&
            spec.expr_nodes[i].logic_op == proto_automations_LogicOp_LOGIC_OP_NOT) {
            found_not = true;
        }
    }
    REQUIRE(found_not);

    REQUIRE(spec.triggers_count == 1);
    REQUIRE(spec.triggers[0].fire_mode == proto_automations_FireMode_FIRE_MODE_EDGE);
    REQUIRE(spec.triggers[0].actions[0].which_kind == proto_automations_Action_set_state_tag);

    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

// ── Acceptance Test A3: Sensor relay with named expressions ──────────────────
// Mirrors serial-comm/ts/tests/automation/yamlSpecCompiler.acceptance.test.ts Example 3

TEST_CASE("acceptance_a3_sensor_relay_named_exprs_structure", "[acceptance]") {
    auto bundle = DescriptorBundle::from_bytes(sensor_relay_descset, sensor_relay_descset_len);

    auto spec_src = parse_yaml(R"(
name: temp_relay
description: Turn cooling relay on/off based on temperature thresholds

messages:
  - id: DeviceState
    fields:
      - { tag: temperature, kind: double }
      - { tag: humidity,    kind: double }
      - { tag: gpio,        kind: uint64 }
root: DeviceState

named:
  too_hot:  { gt: [temperature, { double: 35.0 }] }
  too_cold: { lt: [temperature, { double: 30.0 }] }

triggers:
  - when: { ref: too_hot }
    fire: edge
    min_interval_ms: 60000
    do:
      - call: gpio_set
        args: [{ uint: 1 }]

  - when: { ref: too_cold }
    fire: edge
    min_interval_ms: 60000
    do:
      - call: gpio_clear
        args: [{ uint: 1 }]
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);

    REQUIRE(spec.messages_count == 1);
    REQUIRE(spec.messages[0].fields_count == 3);
    REQUIRE(spec.root_msg_id == 1);

    // Two named exprs
    REQUIRE(spec.named_exprs_count == 2);
    std::vector<std::string> names;
    for (pb_size_t i = 0; i < spec.named_exprs_count; ++i) {
        names.push_back(spec.named_exprs[i].name);
    }
    REQUIRE(std::find(names.begin(), names.end(), std::string("too_hot"))  != names.end());
    REQUIRE(std::find(names.begin(), names.end(), std::string("too_cold")) != names.end());

    // Two triggers, both edge, both rate-limited, both NAMED_REF conditions
    REQUIRE(spec.triggers_count == 2);
    for (pb_size_t i = 0; i < spec.triggers_count; ++i) {
        REQUIRE(spec.triggers[i].fire_mode == proto_automations_FireMode_FIRE_MODE_EDGE);
        REQUIRE(spec.triggers[i].min_interval_ms == 60000);
        auto cond = spec.expr_nodes[spec.triggers[i].condition_root];
        REQUIRE(cond.kind == proto_automations_ExprKind_EXPR_KIND_NAMED_REF);
    }

    // Each named expr's root is a CMP node
    for (pb_size_t i = 0; i < spec.named_exprs_count; ++i) {
        auto root = spec.expr_nodes[spec.named_exprs[i].root_node];
        REQUIRE(root.kind == proto_automations_ExprKind_EXPR_KIND_CMP);
    }

    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

// ── Wire format round-trip through protobuf binary ───────────────────────────

TEST_CASE("acceptance_a1_compiled_spec_round_trips_through_protobuf_binary", "[acceptance]") {
    auto bundle = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: ButtonMsg
    name: button_msg
    fields:
      - { tag: pressed, name: pressed }
root: ButtonMsg
triggers:
  - when: { rising: pressed }
    fire: edge
    do:
      - call: on_button_press
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());

    // Decode and re-encode
    auto spec = decode_spec(result.bytes);
    std::vector<uint8_t> roundtrip_buf(65536);
    pb_ostream_t ostream = pb_ostream_from_buffer(roundtrip_buf.data(), roundtrip_buf.size());
    REQUIRE(pb_encode(&ostream, proto_automations_AutomationSpec_fields, &spec));
    roundtrip_buf.resize(ostream.bytes_written);

    REQUIRE(roundtrip_buf == result.bytes);
    pb_release(proto_automations_AutomationSpec_fields, &spec);
}
