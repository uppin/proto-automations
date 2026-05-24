#include <catch2/catch_test_macros.hpp>

#include "proto_automations/engine.hpp"
#include "proto_automations/metrics.hpp"

#include "test_helpers.hpp"

#include <cstring>
#include <string>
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

static std::vector<std::uint8_t> make_set_state_spec(std::uint32_t msg_id,
                                                      std::uint32_t input_tag,
                                                      std::uint32_t output_tag) {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = msg_id;
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = input_tag;
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = msg_id;

    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 2);
    // Node 0: FIELD_REF to input_tag (trigger condition)
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = input_tag;
    // Node 1: CONST true (SET_STATE value)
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
    s.triggers[0].actions[0].kind.set_state.path[0] = output_tag;
    s.triggers[0].actions[0].kind.set_state.value_expr = 1;

    std::vector<std::uint8_t> blob;
    encode_spec(s, blob);
    return blob;
}

static std::vector<std::uint8_t> make_bool_payload(std::uint32_t field_tag, bool value) {
    std::vector<std::uint8_t> payload;
    append_tag(payload, field_tag, 0);
    append_varint(payload, value ? 1 : 0);
    return payload;
}

// Spec whose trigger condition references a metric path via FIELD_REF
static std::vector<std::uint8_t> make_metric_ref_spec(std::uint32_t msg_id,
                                                       std::uint32_t input_tag,
                                                       const char* handler_name) {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = msg_id;
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = input_tag;
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = msg_id;

    // Condition: global.messages_received > 2
    // Node 0: FIELD_REF {0xFFFE, 1, 1} (global messages_received)
    // Node 1: CONST 2
    // Node 2: GT(0, 1)
    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 3);

    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 3);
    s.expr_nodes[0].field_path[0] = metrics_tags::kRoot;
    s.expr_nodes[0].field_path[1] = metrics_tags::kGlobal;
    s.expr_nodes[0].field_path[2] = metrics_tags::kMessagesReceived;

    s.expr_nodes[1].kind = proto_automations_ExprKind_EXPR_KIND_CONST;
    s.expr_nodes[1].has_const_value = true;
    s.expr_nodes[1].const_value.which_kind = proto_automations_ScalarConst_v_uint64_tag;
    s.expr_nodes[1].const_value.kind.v_uint64 = 2;

    s.expr_nodes[2].kind = proto_automations_ExprKind_EXPR_KIND_CMP;
    s.expr_nodes[2].cmp_op = proto_automations_CmpOp_CMP_OP_GT;
    s.expr_nodes[2].child_indices = pb_alloc<uint32_t>(s.expr_nodes[2].child_indices_count, 2);
    s.expr_nodes[2].child_indices[0] = 0;
    s.expr_nodes[2].child_indices[1] = 1;

    s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
    s.triggers[0].condition_root = 2;
    s.triggers[0].fire_mode = proto_automations_FireMode_FIRE_MODE_EDGE;
    s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
    s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
    s.triggers[0].actions[0].kind.call_handler.name = strdup(handler_name);

    std::vector<std::uint8_t> blob;
    encode_spec(s, blob);
    return blob;
}

// ---------------------------------------------------------------------------
// Acceptance Tests
// ---------------------------------------------------------------------------

TEST_CASE("Global metrics increment across a full message-trigger-action cycle") {
    auto spec = make_bool_edge_handler_spec(1, 5, "act");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("a", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    // Prime with false, then send true to trigger EDGE
    auto pf = make_bool_payload(5, false);
    eng.on_message(1, pf.data(), pf.size());
    auto pt = make_bool_payload(5, true);
    eng.on_message(1, pt.data(), pt.size());

    const auto& m = eng.metrics();
    CHECK(m.messages_received == 2);
    CHECK(m.messages_decoded == 2);
    CHECK(m.state_changes >= 2);
    CHECK(m.triggers_fired == 1);
    CHECK(m.trigger_evaluations >= 2);
    CHECK(m.actions_executed == 1);
    CHECK(m.call_handler_count == 1);
    CHECK(m.spec_loads == 1);
}

TEST_CASE("Per-automation metrics are isolated between two loaded automations") {
    auto spec_a = make_bool_edge_handler_spec(1, 5, "act_a");
    auto spec_b = make_bool_edge_handler_spec(2, 6, "act_b");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("alpha", spec_a.data(), spec_a.size(), err) == Engine::LoadResult::kOk);
    REQUIRE(eng.load_spec("beta", spec_b.data(), spec_b.size(), err) == Engine::LoadResult::kOk);

    // Trigger only alpha: send msg_id=1 with field 5 false then true
    auto pf = make_bool_payload(5, false);
    eng.on_message(1, pf.data(), pf.size());
    auto pt = make_bool_payload(5, true);
    eng.on_message(1, pt.data(), pt.size());

    const auto* ma = eng.automation_metrics("alpha");
    const auto* mb = eng.automation_metrics("beta");
    REQUIRE(ma != nullptr);
    REQUIRE(mb != nullptr);

    CHECK(ma->triggers_fired == 1);
    CHECK(ma->actions_executed == 1);

    // Beta's triggers were evaluated (condition check) but never fired
    CHECK(mb->triggers_fired == 0);
    CHECK(mb->actions_executed == 0);
    CHECK(mb->trigger_evaluations >= 2);
}

TEST_CASE("Metrics appear at reserved state tree paths with correct values") {
    auto spec = make_bool_edge_handler_spec(1, 5, "act");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("x", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    auto pf = make_bool_payload(5, false);
    eng.on_message(1, pf.data(), pf.size());
    auto pt = make_bool_payload(5, true);
    eng.on_message(1, pt.data(), pt.size());

    // Metrics are synced to state tree before the next entry point
    eng.tick();

    const auto* v = eng.state().get_at_path(
        {metrics_tags::kRoot, metrics_tags::kGlobal, metrics_tags::kMessagesReceived});
    REQUIRE(v != nullptr);
    CHECK(v->kind == ValueKind::kUint64);
    CHECK(v->u64 == 2);

    const auto* tf = eng.state().get_at_path(
        {metrics_tags::kRoot, metrics_tags::kGlobal, metrics_tags::kTriggersFired});
    REQUIRE(tf != nullptr);
    CHECK(tf->u64 == 1);
}

TEST_CASE("Automation can reference global metric in a trigger condition via FIELD_REF") {
    // Spec that fires handler when global messages_received > 2
    auto spec = make_metric_ref_spec(1, 5, "metric_trigger");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("mr", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    auto payload = make_bool_payload(5, true);

    // Send 3 messages — the trigger condition (messages_received > 2) should become true
    // on the 3rd+ message (metrics synced at start of each on_message show previous count)
    eng.on_message(1, payload.data(), payload.size());
    eng.on_message(1, payload.data(), payload.size());
    eng.on_message(1, payload.data(), payload.size());
    eng.on_message(1, payload.data(), payload.size());

    CHECK(handlers.calls["metric_trigger"] >= 1);
}

TEST_CASE("Watch on a metric path fires when the metric changes") {
    Engine eng;
    FakeClock clk;
    eng.set_clock(&clk);

    int fire_count = 0;
    Value received;
    auto wid = eng.watch(
        {metrics_tags::kRoot, metrics_tags::kGlobal, metrics_tags::kTicks},
        [&](const Value* /*old_v*/, const Value& new_v) {
            received = new_v;
            fire_count++;
        });

    eng.tick();
    // Sync happens at next entry point
    eng.tick();

    CHECK(fire_count >= 1);
    CHECK(received.kind == ValueKind::kUint64);
    CHECK(received.u64 >= 1);

    eng.unwatch(wid);
}

TEST_CASE("reset_metrics zeros all counters and state tree values") {
    auto spec = make_bool_edge_handler_spec(1, 5, "act");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("r", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    auto pf = make_bool_payload(5, false);
    eng.on_message(1, pf.data(), pf.size());
    auto pt = make_bool_payload(5, true);
    eng.on_message(1, pt.data(), pt.size());

    REQUIRE(eng.metrics().messages_received == 2);

    eng.reset_metrics();

    CHECK(eng.metrics().messages_received == 0);
    CHECK(eng.metrics().triggers_fired == 0);
    CHECK(eng.metrics().actions_executed == 0);
    CHECK(eng.metrics().spec_loads == 0);

    // State tree should also be zeroed
    eng.tick();
    const auto* v = eng.state().get_at_path(
        {metrics_tags::kRoot, metrics_tags::kGlobal, metrics_tags::kMessagesReceived});
    REQUIRE(v != nullptr);
    CHECK(v->u64 == 0);
}

TEST_CASE("Unloading an automation removes its per-auto metrics") {
    auto spec = make_bool_edge_handler_spec(1, 5, "act");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("gone", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    auto pf = make_bool_payload(5, false);
    eng.on_message(1, pf.data(), pf.size());

    REQUIRE(eng.automation_metrics("gone") != nullptr);
    REQUIRE(eng.automation_metrics("gone")->messages_decoded == 1);

    eng.unload("gone");

    CHECK(eng.automation_metrics("gone") == nullptr);
}

TEST_CASE("Paused automation does not increment its per-auto trigger counters") {
    auto spec = make_bool_edge_handler_spec(1, 5, "act");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("p", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    // Prime and fire once
    auto pf = make_bool_payload(5, false);
    eng.on_message(1, pf.data(), pf.size());
    auto pt = make_bool_payload(5, true);
    eng.on_message(1, pt.data(), pt.size());

    const auto* mp = eng.automation_metrics("p");
    REQUIRE(mp != nullptr);
    REQUIRE(mp->triggers_fired == 1);

    // Pause and send more messages — trigger_evaluations should not increment for this auto
    eng.pause("p");
    uint64_t evals_before = mp->trigger_evaluations;

    pf = make_bool_payload(5, false);
    eng.on_message(1, pf.data(), pf.size());
    pt = make_bool_payload(5, true);
    eng.on_message(1, pt.data(), pt.size());

    CHECK(mp->trigger_evaluations == evals_before);
    CHECK(mp->triggers_fired == 1);
}

// ---------------------------------------------------------------------------
// Unit Tests — Metrics struct
// ---------------------------------------------------------------------------

TEST_CASE("Metrics struct initializes to zero and reset works") {
    Metrics m;
    CHECK(m.messages_received == 0);
    CHECK(m.messages_decoded == 0);
    CHECK(m.state_changes == 0);
    CHECK(m.triggers_fired == 0);
    CHECK(m.trigger_evaluations == 0);
    CHECK(m.actions_executed == 0);
    CHECK(m.call_handler_count == 0);
    CHECK(m.emit_message_count == 0);
    CHECK(m.set_state_count == 0);
    CHECK(m.ticks == 0);
    CHECK(m.watch_notifications == 0);
    CHECK(m.spec_loads == 0);

    m.messages_received = 42;
    m.triggers_fired = 7;
    m.reset();
    CHECK(m.messages_received == 0);
    CHECK(m.triggers_fired == 0);
}

// ---------------------------------------------------------------------------
// Unit Tests — Individual counter accuracy
// ---------------------------------------------------------------------------

TEST_CASE("messages_received increments on every on_message call") {
    Engine eng;
    FakeClock clk;
    eng.set_clock(&clk);

    // Send with bogus msg_id that won't decode (no spec loaded)
    std::vector<uint8_t> garbage = {0xFF};
    eng.on_message(999, garbage.data(), garbage.size());
    eng.on_message(999, garbage.data(), garbage.size());
    eng.on_message(999, garbage.data(), garbage.size());

    CHECK(eng.metrics().messages_received == 3);
}

TEST_CASE("messages_decoded increments only on successful decode") {
    auto spec = make_bool_edge_handler_spec(1, 5, "act");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("d", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    // Valid message (decodes successfully)
    auto valid = make_bool_payload(5, true);
    eng.on_message(1, valid.data(), valid.size());

    // Unknown msg_id (decode fails)
    std::vector<uint8_t> garbage = {0xFF};
    eng.on_message(999, garbage.data(), garbage.size());

    CHECK(eng.metrics().messages_received == 2);
    CHECK(eng.metrics().messages_decoded == 1);
}

TEST_CASE("state_changes increments on set_value, set_values, merge, and SET_STATE") {
    auto spec = make_set_state_spec(1, 10, 20);

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("sc", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    uint64_t baseline = eng.metrics().state_changes;

    // set_value
    eng.set_value({99}, Value::Bool(true));
    CHECK(eng.metrics().state_changes == baseline + 1);

    // set_values with 2 assignments
    eng.set_values({{{100}, Value::Bool(true)}, {{101}, Value::Bool(false)}});
    CHECK(eng.metrics().state_changes == baseline + 3);

    // on_message (merge) + SET_STATE action
    auto pf = make_bool_payload(10, false);
    eng.on_message(1, pf.data(), pf.size());
    uint64_t after_prime = eng.metrics().state_changes;

    auto pt = make_bool_payload(10, true);
    eng.on_message(1, pt.data(), pt.size());
    // merge_message adds 1, SET_STATE adds 1
    CHECK(eng.metrics().state_changes >= after_prime + 2);
}

TEST_CASE("state_changes does NOT increment from metric sync writes") {
    Engine eng;
    FakeClock clk;
    eng.set_clock(&clk);

    eng.tick();
    uint64_t sc_after_tick = eng.metrics().state_changes;

    // Another tick syncs metrics to state tree — that should not count as state_changes
    eng.tick();
    CHECK(eng.metrics().state_changes == sc_after_tick);
}

TEST_CASE("triggers_fired increments only when trigger actually fires") {
    auto spec = make_bool_edge_handler_spec(1, 5, "act");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("tf", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    // false → condition is false, trigger doesn't fire
    auto pf = make_bool_payload(5, false);
    eng.on_message(1, pf.data(), pf.size());
    CHECK(eng.metrics().triggers_fired == 0);

    // true → EDGE fires
    auto pt = make_bool_payload(5, true);
    eng.on_message(1, pt.data(), pt.size());
    CHECK(eng.metrics().triggers_fired == 1);

    // true again → EDGE doesn't re-fire (already high)
    eng.on_message(1, pt.data(), pt.size());
    CHECK(eng.metrics().triggers_fired == 1);
}

TEST_CASE("trigger_evaluations increments for every condition eval regardless of result") {
    auto spec = make_bool_edge_handler_spec(1, 5, "act");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("te", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    auto pf = make_bool_payload(5, false);
    eng.on_message(1, pf.data(), pf.size());
    eng.on_message(1, pf.data(), pf.size());
    eng.on_message(1, pf.data(), pf.size());

    // 3 messages → 3 trigger evaluations (one trigger per automation per message)
    CHECK(eng.metrics().trigger_evaluations == 3);
}

TEST_CASE("actions_executed counts each action in a fired trigger") {
    // This spec has 1 trigger with 1 action — verify the count
    auto spec = make_bool_edge_handler_spec(1, 5, "act");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("ae", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    auto pf = make_bool_payload(5, false);
    eng.on_message(1, pf.data(), pf.size());
    auto pt = make_bool_payload(5, true);
    eng.on_message(1, pt.data(), pt.size());

    CHECK(eng.metrics().actions_executed == 1);
    CHECK(eng.metrics().call_handler_count == 1);
    CHECK(eng.metrics().emit_message_count == 0);
    CHECK(eng.metrics().set_state_count == 0);
}

TEST_CASE("emit_message_count tracks EMIT_MESSAGE actions") {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = 5;
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = 1;

    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 1);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = 5;

    s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
    s.triggers[0].condition_root = 0;
    s.triggers[0].fire_mode = proto_automations_FireMode_FIRE_MODE_EDGE;
    s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
    s.triggers[0].actions[0].which_kind = proto_automations_Action_emit_message_tag;
    s.triggers[0].actions[0].kind.emit_message.message_id = 1;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    FakeClock clk;
    FakeHandlers handlers;
    FakeEmit emitter;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);
    eng.set_emit_sink(&emitter);

    std::string err;
    REQUIRE(eng.load_spec("em", blob.data(), blob.size(), err) == Engine::LoadResult::kOk);

    auto pf = make_bool_payload(5, false);
    eng.on_message(1, pf.data(), pf.size());
    auto pt = make_bool_payload(5, true);
    eng.on_message(1, pt.data(), pt.size());

    CHECK(eng.metrics().emit_message_count == 1);
    CHECK(eng.metrics().actions_executed == 1);
    CHECK(eng.metrics().call_handler_count == 0);
}

TEST_CASE("set_state_count tracks SET_STATE actions") {
    auto spec = make_set_state_spec(1, 10, 20);

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("ss", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    // Prime false then true → EDGE fires SET_STATE
    auto pf = make_bool_payload(10, false);
    eng.on_message(1, pf.data(), pf.size());
    auto pt = make_bool_payload(10, true);
    eng.on_message(1, pt.data(), pt.size());

    CHECK(eng.metrics().set_state_count == 1);
    CHECK(eng.metrics().actions_executed == 1);
}

TEST_CASE("ticks increments on each tick call") {
    Engine eng;
    FakeClock clk;
    eng.set_clock(&clk);

    eng.tick();
    eng.tick();
    eng.tick();

    CHECK(eng.metrics().ticks == 3);
}

TEST_CASE("watch_notifications increments for each watch callback invocation") {
    Engine eng;

    auto wid = eng.watch({50}, [](const Value*, const Value&) {});

    eng.set_value({50}, Value::Bool(true));
    eng.set_value({50}, Value::Bool(false));

    CHECK(eng.metrics().watch_notifications == 2);

    eng.unwatch(wid);
}

TEST_CASE("spec_loads increments on successful load_spec") {
    auto spec = make_bool_edge_handler_spec(1, 5, "act");

    FakeClock clk;
    Engine eng;
    eng.set_clock(&clk);

    std::string err;
    REQUIRE(eng.load_spec("s1", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);
    REQUIRE(eng.load_spec("s2", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    CHECK(eng.metrics().spec_loads == 2);

    // Failed load should NOT increment
    std::vector<uint8_t> garbage = {0x00};
    eng.load_spec("s3", garbage.data(), garbage.size(), err);
    CHECK(eng.metrics().spec_loads == 2);
}

TEST_CASE("Per-auto metrics track only their automation's activity") {
    auto spec_a = make_bool_edge_handler_spec(1, 5, "act_a");
    auto spec_b = make_bool_edge_handler_spec(2, 6, "act_b");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("aa", spec_a.data(), spec_a.size(), err) == Engine::LoadResult::kOk);
    REQUIRE(eng.load_spec("bb", spec_b.data(), spec_b.size(), err) == Engine::LoadResult::kOk);

    // Fire only automation aa (msg_id=1, field 5)
    auto pf = make_bool_payload(5, false);
    eng.on_message(1, pf.data(), pf.size());
    auto pt = make_bool_payload(5, true);
    eng.on_message(1, pt.data(), pt.size());

    const auto* ma = eng.automation_metrics("aa");
    const auto* mb = eng.automation_metrics("bb");
    REQUIRE(ma != nullptr);
    REQUIRE(mb != nullptr);

    CHECK(ma->triggers_fired == 1);
    CHECK(ma->call_handler_count == 1);
    CHECK(mb->triggers_fired == 0);
    CHECK(mb->call_handler_count == 0);
}

TEST_CASE("Per-auto metrics reset on hot reload") {
    auto spec = make_bool_edge_handler_spec(1, 5, "act");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("hr", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    auto pf = make_bool_payload(5, false);
    eng.on_message(1, pf.data(), pf.size());
    auto pt = make_bool_payload(5, true);
    eng.on_message(1, pt.data(), pt.size());

    REQUIRE(eng.automation_metrics("hr")->triggers_fired == 1);

    // Hot reload same name
    REQUIRE(eng.load_spec("hr", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    CHECK(eng.automation_metrics("hr")->triggers_fired == 0);
}

TEST_CASE("Per-auto metrics removed on unload") {
    auto spec = make_bool_edge_handler_spec(1, 5, "act");

    FakeClock clk;
    Engine eng;
    eng.set_clock(&clk);

    std::string err;
    REQUIRE(eng.load_spec("rm", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);
    REQUIRE(eng.automation_metrics("rm") != nullptr);

    eng.unload("rm");
    CHECK(eng.automation_metrics("rm") == nullptr);
}

TEST_CASE("automation_metrics_tag produces deterministic hash") {
    uint32_t h1 = Engine::automation_metrics_tag("test_auto");
    uint32_t h2 = Engine::automation_metrics_tag("test_auto");
    uint32_t h3 = Engine::automation_metrics_tag("other_auto");

    CHECK(h1 == h2);
    CHECK(h1 != h3);
    CHECK(h1 != 0);
}

TEST_CASE("Sync only writes changed values — no spurious watch callbacks") {
    Engine eng;
    FakeClock clk;
    eng.set_clock(&clk);

    int fire_count = 0;
    auto wid = eng.watch(
        {metrics_tags::kRoot, metrics_tags::kGlobal, metrics_tags::kTicks},
        [&](const Value*, const Value&) { fire_count++; });

    // First tick → metrics change → sync writes ticks=1
    eng.tick();
    // Second tick → sync writes ticks=1→2 (changed, should fire)
    eng.tick();
    int fires_after_two_ticks = fire_count;

    // Now do 3 more ticks — each should fire exactly once for the ticks field
    eng.tick();
    eng.tick();
    eng.tick();

    // Each tick changes the ticks counter, so each sync should fire the watch exactly once
    CHECK(fire_count == fires_after_two_ticks + 3);

    eng.unwatch(wid);
}

TEST_CASE("Metric paths use reserved tag 0xFFFE distinct from user state") {
    Engine eng;

    // User sets a value at a normal path
    eng.set_value({1}, Value::Bool(true));
    // Metric root should not collide
    const auto* user_val = eng.state().get_at_path({1});
    REQUIRE(user_val != nullptr);
    CHECK(user_val->kind == ValueKind::kBool);
    CHECK(user_val->b == true);

    // Force metric sync
    eng.tick();

    // Metric path should be separate
    const auto* metric_val = eng.state().get_at_path(
        {metrics_tags::kRoot, metrics_tags::kGlobal, metrics_tags::kTicks});
    REQUIRE(metric_val != nullptr);
    CHECK(metric_val->kind == ValueKind::kUint64);

    // User value should be unaffected
    user_val = eng.state().get_at_path({1});
    REQUIRE(user_val != nullptr);
    CHECK(user_val->kind == ValueKind::kBool);
    CHECK(user_val->b == true);
}
