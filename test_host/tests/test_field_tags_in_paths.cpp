#include <catch2/catch_test_macros.hpp>

#include "proto_automations/compiler/descriptor_bundle.hpp"
#include "proto_automations/compiler/yaml_io.hpp"
#include "proto_automations/compiler/compile.hpp"

#include "automation_spec.pb.h"
#include <pb_decode.h>

#include "../fixtures/sensor_relay_descset.h"
#include "../fixtures/ble_pairing_descset.h"

#include <type_traits>

using namespace proto_automations::compiler;

static proto_automations_AutomationSpec decode_spec(const std::vector<uint8_t>& bytes) {
    proto_automations_AutomationSpec s = proto_automations_AutomationSpec_init_zero;
    pb_istream_t stream = pb_istream_from_buffer(bytes.data(), bytes.size());
    REQUIRE(pb_decode(&stream, proto_automations_AutomationSpec_fields, &s));
    return s;
}

// ── Static type checks: proto schema uses uint32_t for all path arrays ────────

TEST_CASE("field_tags_static_field_path_array_type_is_uint32", "[field_tags]") {
    // Compile-time check: ExprNode.field_path is uint32_t*
    static_assert(
        std::is_same_v<decltype(proto_automations_ExprNode{}.field_path), uint32_t*>,
        "ExprNode.field_path must be uint32_t*"
    );
}

TEST_CASE("field_tags_static_set_state_path_array_type_is_uint32", "[field_tags]") {
    static_assert(
        std::is_same_v<decltype(proto_automations_SetStateAction{}.path), uint32_t*>,
        "SetStateAction.path must be uint32_t*"
    );
}

TEST_CASE("field_tags_static_held_value_source_path_array_type_is_uint32", "[field_tags]") {
    static_assert(
        std::is_same_v<decltype(proto_automations_HeldValueBinding{}.source_path), uint32_t*>,
        "HeldValueBinding.source_path must be uint32_t*"
    );
}

TEST_CASE("field_tags_static_held_value_output_path_array_type_is_uint32", "[field_tags]") {
    static_assert(
        std::is_same_v<decltype(proto_automations_HeldValueBinding{}.output_path), uint32_t*>,
        "HeldValueBinding.output_path must be uint32_t*"
    );
}

TEST_CASE("field_tags_static_field_assign_path_array_type_is_uint32", "[field_tags]") {
    static_assert(
        std::is_same_v<decltype(proto_automations_FieldAssign{}.path), uint32_t*>,
        "FieldAssign.path must be uint32_t*"
    );
}

// ── Runtime checks: compiled YAML paths contain integer tag numbers ───────────

TEST_CASE("field_tags_field_ref_path_contains_proto_field_tag_integer", "[field_tags]") {
    auto bundle = DescriptorBundle::from_bytes(sensor_relay_descset, sensor_relay_descset_len);
    // gpio = field number 40 in sensor_relay.proto
    auto spec_src = parse_yaml(R"(
messages:
  - id: DeviceState
    fields:
      - { tag: gpio, kind: uint64 }
root: DeviceState
triggers:
  - when: gpio
    do: [{ call: noop }]
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);

    // FIELD_REF path must be [40] (the proto field number), not a name-hash or index
    REQUIRE(spec.expr_nodes_count >= 1);
    REQUIRE(spec.expr_nodes[0].kind == proto_automations_ExprKind_EXPR_KIND_FIELD_REF);
    REQUIRE(spec.expr_nodes[0].field_path_count == 1);
    REQUIRE(spec.expr_nodes[0].field_path[0] == 40);

    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

TEST_CASE("field_tags_set_state_path_contains_proto_field_tag_integer", "[field_tags]") {
    auto bundle = DescriptorBundle::from_bytes(sensor_relay_descset, sensor_relay_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: DeviceState
    fields:
      - { tag: temperature, kind: double }
root: DeviceState
triggers:
  - when: temperature
    do:
      - set:
          path: temperature
          value: temperature
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);

    // SetStateAction.path must be [1] (temperature = tag 1)
    REQUIRE(spec.triggers_count == 1);
    REQUIRE(spec.triggers[0].actions[0].which_kind == proto_automations_Action_set_state_tag);
    REQUIRE(spec.triggers[0].actions[0].kind.set_state.path_count == 1);
    REQUIRE(spec.triggers[0].actions[0].kind.set_state.path[0] == 1);

    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

TEST_CASE("field_tags_held_value_paths_contain_proto_field_tag_integers", "[field_tags]") {
    auto bundle = DescriptorBundle::from_bytes(sensor_relay_descset, sensor_relay_descset_len);
    // source = humidity (tag 2), output = synthetic tag 99
    auto spec_src = parse_yaml(R"(
messages:
  - id: DeviceState
    fields:
      - { tag: humidity, kind: double }
root: DeviceState
held_values:
  - source: humidity
    output: "99"
    hold_ms: 1000
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);

    REQUIRE(spec.held_values_count == 1);
    REQUIRE(spec.held_values[0].source_path_count == 1);
    REQUIRE(spec.held_values[0].source_path[0] == 2); // humidity = tag 2
    REQUIRE(spec.held_values[0].output_path_count == 1);
    REQUIRE(spec.held_values[0].output_path[0] == 99);

    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

TEST_CASE("field_tags_emit_message_assigns_paths_contain_proto_field_tag_integers",
          "[field_tags]") {
    auto bundle = DescriptorBundle::from_bytes(sensor_relay_descset, sensor_relay_descset_len);
    // temperature = tag 1
    auto spec_src = parse_yaml(R"(
messages:
  - id: DeviceState
    fields:
      - { tag: temperature, kind: double }
root: DeviceState
triggers:
  - when: temperature
    do:
      - emit:
          message: DeviceState
          assigns:
            - { path: temperature, value: { double: 0.0 } }
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);

    REQUIRE(spec.triggers[0].actions[0].which_kind == proto_automations_Action_emit_message_tag);
    auto& emit = spec.triggers[0].actions[0].kind.emit_message;
    REQUIRE(emit.assigns_count == 1);
    REQUIRE(emit.assigns[0].path_count == 1);
    REQUIRE(emit.assigns[0].path[0] == 1); // temperature = tag 1

    pb_release(proto_automations_AutomationSpec_fields, &spec);
}

TEST_CASE("field_tags_dotted_path_produces_two_element_uint32_array", "[field_tags]") {
    // strict:false, external paths expressed as dotted integer pairs
    auto bundle = DescriptorBundle::from_bytes(ble_pairing_descset, ble_pairing_descset_len);
    auto spec_src = parse_yaml(R"(
messages:
  - id: DisplayMsg
    fields: []
root: DisplayMsg
strict: false
triggers:
  - when: "17.30"
    do: [{ call: noop }]
)");
    auto result = compile(spec_src, bundle);
    REQUIRE(result.error.empty());
    auto spec = decode_spec(result.bytes);

    REQUIRE(spec.expr_nodes_count >= 1);
    REQUIRE(spec.expr_nodes[0].kind == proto_automations_ExprKind_EXPR_KIND_FIELD_REF);
    REQUIRE(spec.expr_nodes[0].field_path_count == 2);
    REQUIRE(spec.expr_nodes[0].field_path[0] == 17);
    REQUIRE(spec.expr_nodes[0].field_path[1] == 30);

    pb_release(proto_automations_AutomationSpec_fields, &spec);
}
