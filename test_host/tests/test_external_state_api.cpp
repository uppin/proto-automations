#include <catch2/catch_test_macros.hpp>

#include "proto_automations/engine.hpp"

#include "test_helpers.hpp"

#include <cstring>
#include <vector>

using namespace proto_automations;
using namespace proto_automations::test;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static std::vector<std::uint8_t> make_bool_edge_handler_spec(std::uint32_t msg_id,
                                                              std::uint32_t field_tag,
                                                              const char* handler_name) {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = msg_id;
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = field_tag;
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = msg_id;

    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 1);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = field_tag;

    s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
    s.triggers[0].condition_root = 0;
    s.triggers[0].fire_mode = proto_automations_FireMode_FIRE_MODE_EDGE;
    s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
    s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
    s.triggers[0].actions[0].kind.call_handler.name = strdup(handler_name);

    std::vector<std::uint8_t> blob;
    encode_spec(s, blob);
    return blob;
}

static std::vector<std::uint8_t> make_bool_payload(std::uint32_t field_tag, bool value) {
    std::vector<std::uint8_t> payload;
    test::append_tag(payload, field_tag, 0);
    test::append_varint(payload, value ? 1 : 0);
    return payload;
}

// ---------------------------------------------------------------------------
// Acceptance Tests — External State API
// ---------------------------------------------------------------------------

TEST_CASE("Batch set_values triggers automation re-evaluation") {
    // Load an automation that watches field 5 (bool EDGE) and calls "triggered"
    auto spec = make_bool_edge_handler_spec(1, 5, "triggered");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("auto", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    // Set field 5 = false initially via set_values
    eng.set_values({{{5}, Value::Bool(false)}});
    REQUIRE(handlers.calls["triggered"] == 0);

    // Batch set field 5 = true — should trigger the EDGE automation
    eng.set_values({{{5}, Value::Bool(true)}});
    CHECK(handlers.calls["triggered"] == 1);
}

TEST_CASE("Watch fires on external set_value") {
    Engine eng;

    bool had_old = false;
    Value received_old;
    Value received_new;
    int fire_count = 0;

    auto wid = eng.watch({10}, [&](const Value* old_v, const Value& new_v) {
        had_old = (old_v != nullptr);
        if (old_v) received_old = *old_v;
        received_new = new_v;
        fire_count++;
    });

    // First set — no previous value
    eng.set_value({10}, Value::Int64(42));
    REQUIRE(fire_count == 1);
    CHECK_FALSE(had_old);
    CHECK(received_new.kind == ValueKind::kInt64);
    CHECK(received_new.i64 == 42);

    // Second set — has previous value
    eng.set_value({10}, Value::Int64(99));
    REQUIRE(fire_count == 2);
    CHECK(had_old);
    CHECK(received_old.kind == ValueKind::kInt64);
    CHECK(received_old.i64 == 42);
    CHECK(received_new.i64 == 99);

    eng.unwatch(wid);
}

TEST_CASE("Watch fires on incoming protobuf message") {
    auto spec = make_bool_edge_handler_spec(1, 7, "ignored");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("auto", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    int fire_count = 0;
    Value watch_new;
    auto wid = eng.watch({7}, [&](const Value* /*old_v*/, const Value& new_v) {
        watch_new = new_v;
        fire_count++;
    });

    auto payload = make_bool_payload(7, true);
    eng.on_message(1, payload.data(), payload.size());

    CHECK(fire_count == 1);
    CHECK(watch_new.kind == ValueKind::kBool);
    CHECK(watch_new.b == true);

    eng.unwatch(wid);
}

TEST_CASE("Watch fires on SET_STATE trigger action") {
    // Spec: watches field 1 (EDGE), on fire → SetState field 20 = true
    SpecGuard sg;
    {
        auto& s = sg.spec;
        s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
        s.messages[0].id = 1;
        s.messages[0].fields =
            pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
        s.messages[0].fields[0].tag = 1;
        s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
        s.root_msg_id = 1;

        s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 2);
        s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
        s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
        s.expr_nodes[0].field_path[0] = 1;
        s.expr_nodes[1].kind = proto_automations_ExprKind_EXPR_KIND_CONST;
        s.expr_nodes[1].has_const_value = true;
        s.expr_nodes[1].const_value.which_kind = proto_automations_ScalarConst_v_bool_tag;
        s.expr_nodes[1].const_value.kind.v_bool = true;

        s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
        s.triggers[0].condition_root = 0;
        s.triggers[0].fire_mode = proto_automations_FireMode_FIRE_MODE_EDGE;
        s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
        s.triggers[0].actions[0].which_kind = proto_automations_Action_set_state_tag;
        s.triggers[0].actions[0].kind.set_state.path =
            pb_alloc<uint32_t>(s.triggers[0].actions[0].kind.set_state.path_count, 1);
        s.triggers[0].actions[0].kind.set_state.path[0] = 20;
        s.triggers[0].actions[0].kind.set_state.value_expr = 1;
    }
    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(sg.spec, blob));

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("writer", blob.data(), blob.size(), err) == Engine::LoadResult::kOk);

    int fire_count = 0;
    Value watch_new;
    auto wid = eng.watch({20}, [&](const Value* /*old_v*/, const Value& new_v) {
        watch_new = new_v;
        fire_count++;
    });

    // Send false then true to trigger EDGE → SET_STATE on field 20
    auto pf = make_bool_payload(1, false);
    eng.on_message(1, pf.data(), pf.size());
    REQUIRE(fire_count == 0);

    auto pt = make_bool_payload(1, true);
    eng.on_message(1, pt.data(), pt.size());

    CHECK(fire_count == 1);
    CHECK(watch_new.kind == ValueKind::kBool);
    CHECK(watch_new.b == true);

    eng.unwatch(wid);
}

TEST_CASE("Unwatch stops notifications") {
    Engine eng;

    int fire_count = 0;
    auto wid = eng.watch({3}, [&](const Value* /*old_v*/, const Value& /*new_v*/) {
        fire_count++;
    });

    eng.set_value({3}, Value::Bool(true));
    REQUIRE(fire_count == 1);

    REQUIRE(eng.unwatch(wid));

    eng.set_value({3}, Value::Bool(false));
    CHECK(fire_count == 1);
}

TEST_CASE("Multiple watches on same path both fire") {
    Engine eng;

    int count_a = 0;
    int count_b = 0;

    auto wid_a = eng.watch({8}, [&](const Value*, const Value&) { count_a++; });
    auto wid_b = eng.watch({8}, [&](const Value*, const Value&) { count_b++; });

    eng.set_value({8}, Value::Double(3.14));

    CHECK(count_a == 1);
    CHECK(count_b == 1);

    eng.unwatch(wid_a);
    eng.unwatch(wid_b);
}

TEST_CASE("Watch path isolation — different paths do not cross-fire") {
    Engine eng;

    int count_x = 0;
    int count_y = 0;

    auto wid_x = eng.watch({100}, [&](const Value*, const Value&) { count_x++; });
    auto wid_y = eng.watch({200}, [&](const Value*, const Value&) { count_y++; });

    eng.set_value({100}, Value::Bool(true));
    CHECK(count_x == 1);
    CHECK(count_y == 0);

    eng.set_value({200}, Value::Bool(true));
    CHECK(count_x == 1);
    CHECK(count_y == 1);

    eng.unwatch(wid_x);
    eng.unwatch(wid_y);
}
