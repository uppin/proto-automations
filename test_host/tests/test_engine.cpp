#include <catch2/catch_test_macros.hpp>

#include "proto_automations/engine.hpp"

#include "test_helpers.hpp"

#include <cstring>

using namespace proto_automations;
using namespace proto_automations::test;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static std::vector<std::uint8_t> make_bool_edge_spec(std::uint32_t msg_id,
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

static std::vector<std::uint8_t> make_minimal_spec(std::uint32_t msg_id) {
    SpecGuard sg;
    auto& s = sg.spec;
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = msg_id;
    s.root_msg_id = msg_id;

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

static std::vector<std::uint8_t> make_two_bool_payload(std::uint32_t tag_a, bool val_a,
                                                        std::uint32_t tag_b, bool val_b) {
    std::vector<std::uint8_t> payload;
    test::append_tag(payload, tag_a, 0);
    test::append_varint(payload, val_a ? 1 : 0);
    test::append_tag(payload, tag_b, 0);
    test::append_varint(payload, val_b ? 1 : 0);
    return payload;
}

// ---------------------------------------------------------------------------
// Acceptance Tests (Step 6)
// ---------------------------------------------------------------------------

TEST_CASE("Two automations fire triggers on shared state") {
    // Spec A: msg_id=1, watches field tag=1 (bool EDGE), calls "alpha"
    // Spec B: msg_id=1, watches field tag=2 (bool EDGE), calls "beta"
    // Both specs define the same msg_id with two bool fields so decode succeeds.

    auto build_two_field_spec = [](std::uint32_t watch_tag, const char* handler) {
        SpecGuard sg;
        auto& s = sg.spec;

        s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
        s.messages[0].id = 1;
        s.messages[0].fields =
            pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 2);
        s.messages[0].fields[0].tag = 1;
        s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
        s.messages[0].fields[1].tag = 2;
        s.messages[0].fields[1].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
        s.root_msg_id = 1;

        s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 1);
        s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
        s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
        s.expr_nodes[0].field_path[0] = watch_tag;

        s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
        s.triggers[0].condition_root = 0;
        s.triggers[0].fire_mode = proto_automations_FireMode_FIRE_MODE_EDGE;
        s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
        s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
        s.triggers[0].actions[0].kind.call_handler.name = strdup(handler);

        std::vector<std::uint8_t> blob;
        encode_spec(s, blob);
        return blob;
    };

    auto spec_a = build_two_field_spec(1, "alpha");
    auto spec_b = build_two_field_spec(2, "beta");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("a", spec_a.data(), spec_a.size(), err) == Engine::LoadResult::kOk);
    REQUIRE(eng.load_spec("b", spec_b.data(), spec_b.size(), err) == Engine::LoadResult::kOk);

    // Send initial false/false
    auto p0 = make_two_bool_payload(1, false, 2, false);
    eng.on_message(1, p0.data(), p0.size());

    REQUIRE(handlers.calls["alpha"] == 0);
    REQUIRE(handlers.calls["beta"] == 0);

    // Send both true — rising edge for both
    auto p1 = make_two_bool_payload(1, true, 2, true);
    eng.on_message(1, p1.data(), p1.size());

    CHECK(handlers.calls["alpha"] == 1);
    CHECK(handlers.calls["beta"] == 1);
}

TEST_CASE("Unloading an automation stops its triggers") {
    auto spec_a = make_bool_edge_spec(1, 1, "alpha");
    auto spec_b = make_bool_edge_spec(1, 1, "beta");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("a", spec_a.data(), spec_a.size(), err) == Engine::LoadResult::kOk);
    REQUIRE(eng.load_spec("b", spec_b.data(), spec_b.size(), err) == Engine::LoadResult::kOk);

    // Initial false
    auto pf = make_bool_payload(1, false);
    eng.on_message(1, pf.data(), pf.size());

    // Rising edge — both fire
    auto pt = make_bool_payload(1, true);
    eng.on_message(1, pt.data(), pt.size());
    REQUIRE(handlers.calls["alpha"] == 1);
    REQUIRE(handlers.calls["beta"] == 1);

    // Unload "a"
    REQUIRE(eng.unload("a"));
    REQUIRE_FALSE(eng.has_automation("a"));

    // Reset state: false then true again
    eng.on_message(1, pf.data(), pf.size());
    eng.on_message(1, pt.data(), pt.size());

    CHECK(handlers.calls["alpha"] == 1); // did not fire again
    CHECK(handlers.calls["beta"] == 2);  // fired again
}

TEST_CASE("Pause stops triggers, resume re-enables them") {
    auto spec = make_bool_edge_spec(1, 1, "action");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("x", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    // Initial false, then rising edge
    auto pf = make_bool_payload(1, false);
    auto pt = make_bool_payload(1, true);
    eng.on_message(1, pf.data(), pf.size());
    eng.on_message(1, pt.data(), pt.size());
    REQUIRE(handlers.calls["action"] == 1);

    // Pause — triggers should not fire
    REQUIRE(eng.pause("x"));
    REQUIRE(eng.is_paused("x"));

    eng.on_message(1, pf.data(), pf.size());
    eng.on_message(1, pt.data(), pt.size());
    CHECK(handlers.calls["action"] == 1); // no change

    // Resume — triggers work again
    REQUIRE(eng.resume("x"));
    REQUIRE_FALSE(eng.is_paused("x"));

    // Need another false→true cycle to produce a rising edge
    eng.on_message(1, pf.data(), pf.size());
    eng.on_message(1, pt.data(), pt.size());
    CHECK(handlers.calls["action"] == 2);
}

TEST_CASE("SetStateAction from one automation is visible to another") {
    // Spec A ("a_writer"): watches field 1 (EDGE), on fire → SetState field 3 = true
    SpecGuard sg_a;
    {
        auto& s = sg_a.spec;
        s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
        s.messages[0].id = 1;
        s.messages[0].fields =
            pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
        s.messages[0].fields[0].tag = 1;
        s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
        s.root_msg_id = 1;

        s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 2);
        // [0] FIELD_REF path=[1] — trigger condition
        s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
        s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
        s.expr_nodes[0].field_path[0] = 1;
        // [1] CONST true — value for SetState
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
        s.triggers[0].actions[0].kind.set_state.path[0] = 3;
        s.triggers[0].actions[0].kind.set_state.value_expr = 1;
    }
    std::vector<std::uint8_t> blob_a;
    REQUIRE(encode_spec(sg_a.spec, blob_a));

    // Spec B ("b_reader"): watches field 3 (EDGE), calls "cross"
    SpecGuard sg_b;
    {
        auto& s = sg_b.spec;
        s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
        s.messages[0].id = 1;
        s.messages[0].fields =
            pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
        s.messages[0].fields[0].tag = 1;
        s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
        s.root_msg_id = 1;

        s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 1);
        s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
        s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
        s.expr_nodes[0].field_path[0] = 3;

        s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
        s.triggers[0].condition_root = 0;
        s.triggers[0].fire_mode = proto_automations_FireMode_FIRE_MODE_EDGE;
        s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
        s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
        s.triggers[0].actions[0].kind.call_handler.name = strdup("cross");
    }
    std::vector<std::uint8_t> blob_b;
    REQUIRE(encode_spec(sg_b.spec, blob_b));

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("a_writer", blob_a.data(), blob_a.size(), err) ==
            Engine::LoadResult::kOk);
    REQUIRE(eng.load_spec("b_reader", blob_b.data(), blob_b.size(), err) ==
            Engine::LoadResult::kOk);

    // Send false (initial)
    auto pf = make_bool_payload(1, false);
    eng.on_message(1, pf.data(), pf.size());

    // Send true — A fires, sets field 3 = true
    auto pt = make_bool_payload(1, true);
    eng.on_message(1, pt.data(), pt.size());
    eng.tick(); // ensure B has a chance to see the state change

    CHECK(handlers.calls["cross"] == 1);

    // Verify field 3 is actually set in the shared state tree
    const Value* f3 = eng.state().get_at_path({3});
    REQUIRE(f3 != nullptr);
    CHECK(f3->kind == ValueKind::kBool);
    CHECK(f3->b == true);
}

TEST_CASE("on_message merges decoded fields instead of replacing root") {
    // Spec A: msg_id=1, field tag=1 (BOOL)
    // Spec B: msg_id=2, field tag=2 (BOOL)
    // After sending both messages, state tree should have both fields.

    auto build_single_field_spec = [](std::uint32_t msg_id, std::uint32_t field_tag) {
        SpecGuard sg;
        auto& s = sg.spec;
        s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
        s.messages[0].id = msg_id;
        s.messages[0].fields =
            pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
        s.messages[0].fields[0].tag = field_tag;
        s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
        s.root_msg_id = msg_id;
        std::vector<std::uint8_t> blob;
        encode_spec(s, blob);
        return blob;
    };

    auto spec_a = build_single_field_spec(1, 1);
    auto spec_b = build_single_field_spec(2, 2);

    FakeClock clk;
    Engine eng;
    eng.set_clock(&clk);

    std::string err;
    REQUIRE(eng.load_spec("a", spec_a.data(), spec_a.size(), err) == Engine::LoadResult::kOk);
    REQUIRE(eng.load_spec("b", spec_b.data(), spec_b.size(), err) == Engine::LoadResult::kOk);

    // Send msg_id=1 with field 1 = true
    auto p1 = make_bool_payload(1, true);
    eng.on_message(1, p1.data(), p1.size());

    const Value* f1 = eng.state().get_at_path({1});
    REQUIRE(f1 != nullptr);
    CHECK(f1->b == true);

    // Send msg_id=2 with field 2 = true
    auto p2 = make_bool_payload(2, true);
    eng.on_message(2, p2.data(), p2.size());

    // Both fields should exist (merge, not replace)
    f1 = eng.state().get_at_path({1});
    REQUIRE(f1 != nullptr);
    CHECK(f1->b == true);

    const Value* f2 = eng.state().get_at_path({2});
    REQUIRE(f2 != nullptr);
    CHECK(f2->b == true);
}

// ---------------------------------------------------------------------------
// Unit Tests (Step 7)
// ---------------------------------------------------------------------------

TEST_CASE("load_spec succeeds and has_automation reports true") {
    auto spec = make_minimal_spec(1);
    Engine eng;
    std::string err;
    REQUIRE(eng.load_spec("test", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);
    CHECK(eng.has_automation("test"));
    CHECK(eng.active_spec("test") != nullptr);
}

TEST_CASE("load_spec with same name replaces the automation") {
    auto spec_a = make_minimal_spec(10);
    auto spec_b = make_minimal_spec(20);

    Engine eng;
    std::string err;
    REQUIRE(eng.load_spec("x", spec_a.data(), spec_a.size(), err) == Engine::LoadResult::kOk);
    REQUIRE(eng.active_spec("x")->spec.root_msg_id == 10);

    REQUIRE(eng.load_spec("x", spec_b.data(), spec_b.size(), err) == Engine::LoadResult::kOk);
    CHECK(eng.active_spec("x")->spec.root_msg_id == 20);
    CHECK(eng.automation_names().size() == 1);
}

TEST_CASE("load_spec with invalid data returns error, keeps existing") {
    auto good = make_minimal_spec(5);
    Engine eng;
    std::string err;
    REQUIRE(eng.load_spec("x", good.data(), good.size(), err) == Engine::LoadResult::kOk);

    // Bad spec: root_msg_id doesn't match any message
    SpecGuard sg;
    auto& bad = sg.spec;
    bad.messages = pb_alloc<proto_automations_MessageDescriptor>(bad.messages_count, 1);
    bad.messages[0].id = 1;
    bad.root_msg_id = 99;
    std::vector<std::uint8_t> bad_blob;
    REQUIRE(encode_spec(bad, bad_blob));

    CHECK(eng.load_spec("x", bad_blob.data(), bad_blob.size(), err) ==
          Engine::LoadResult::kValidateFailed);
    CHECK(eng.has_automation("x"));
    CHECK(eng.active_spec("x")->spec.root_msg_id == 5);
}

TEST_CASE("unload returns true for known name, false for unknown") {
    auto spec = make_minimal_spec(1);
    Engine eng;
    std::string err;
    eng.load_spec("exists", spec.data(), spec.size(), err);

    CHECK(eng.unload("exists") == true);
    CHECK(eng.has_automation("exists") == false);
    CHECK(eng.unload("never_loaded") == false);
}

TEST_CASE("pause and resume return false for unknown names") {
    Engine eng;
    CHECK(eng.pause("ghost") == false);
    CHECK(eng.resume("ghost") == false);
}

TEST_CASE("automation_names returns all loaded names") {
    auto spec = make_minimal_spec(1);
    Engine eng;
    std::string err;
    eng.load_spec("c", spec.data(), spec.size(), err);
    eng.load_spec("a", spec.data(), spec.size(), err);
    eng.load_spec("b", spec.data(), spec.size(), err);

    auto names = eng.automation_names();
    REQUIRE(names.size() == 3);
    // std::map iteration is alphabetical
    CHECK(names[0] == "a");
    CHECK(names[1] == "b");
    CHECK(names[2] == "c");
}

TEST_CASE("is_paused reflects pause/resume state") {
    auto spec = make_minimal_spec(1);
    Engine eng;
    std::string err;
    eng.load_spec("x", spec.data(), spec.size(), err);

    CHECK(eng.is_paused("x") == false);
    eng.pause("x");
    CHECK(eng.is_paused("x") == true);
    eng.resume("x");
    CHECK(eng.is_paused("x") == false);
}

TEST_CASE("active_spec returns nullptr for unknown name") {
    Engine eng;
    CHECK(eng.active_spec("nope") == nullptr);
}

TEST_CASE("tick with all automations paused does nothing") {
    auto spec = make_bool_edge_spec(1, 1, "should_not_fire");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    eng.load_spec("x", spec.data(), spec.size(), err);

    // Rising edge fires the trigger once before pause
    auto pt = make_bool_payload(1, true);
    eng.on_message(1, pt.data(), pt.size());
    REQUIRE(handlers.calls["should_not_fire"] == 1);

    eng.pause("x");

    // Tick while paused — no additional fires
    eng.tick();
    eng.tick();
    CHECK(handlers.calls["should_not_fire"] == 1);
}

TEST_CASE("on_message with no automations loaded does nothing") {
    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    auto pt = make_bool_payload(1, true);
    eng.on_message(1, pt.data(), pt.size());
    eng.tick();

    CHECK(handlers.calls.empty());
}

TEST_CASE("load_spec_from_tree adopts static spec without pb_decode") {
    static proto_automations_MessageDescriptor messages[1];
    static proto_automations_FieldDescriptor msg_fields[1];
    static proto_automations_ExprNode expr_nodes[2];
    static uint32_t field_path[1];
    static uint32_t edge_child[1];
    static proto_automations_Trigger triggers[1];
    static proto_automations_Action actions[1];

    static proto_automations_AutomationSpec tree =
        proto_automations_AutomationSpec_init_zero;
    static bool init = false;
    if (!init) {
        tree.messages = messages;
        tree.messages_count = 1;
        messages[0].id = 1;
        messages[0].fields = msg_fields;
        messages[0].fields_count = 1;
        msg_fields[0].tag = 1;
        msg_fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
        tree.root_msg_id = 1;

        tree.expr_nodes = expr_nodes;
        tree.expr_nodes_count = 2;
        expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
        expr_nodes[0].field_path = field_path;
        expr_nodes[0].field_path_count = 1;
        field_path[0] = 1;

        expr_nodes[1].kind = proto_automations_ExprKind_EXPR_KIND_EDGE;
        expr_nodes[1].edge_kind = proto_automations_EdgeKind_EDGE_KIND_RISING;
        expr_nodes[1].child_indices = edge_child;
        expr_nodes[1].child_indices_count = 1;
        edge_child[0] = 0;

        tree.triggers = triggers;
        tree.triggers_count = 1;
        // condition_root=0 is the FIELD_REF node; FIRE_MODE_EDGE in the dispatcher
        // fires when the condition itself transitions false→true, which happens on the
        // first on_message.  Using condition_root=1 (the EDGE_RISING node) would
        // require two evaluations because ExprEvaluator skips detection on first call
        // (no previous state), so the handler would never fire.
        triggers[0].condition_root = 0;
        triggers[0].fire_mode = proto_automations_FireMode_FIRE_MODE_EDGE;
        triggers[0].actions = actions;
        triggers[0].actions_count = 1;
        actions[0].which_kind = proto_automations_Action_call_handler_tag;
        actions[0].kind.call_handler.name = const_cast<char*>("on_press");

        init = true;
    }

    Engine eng;
    std::string err;
    FakeHandlers handlers;
    eng.set_handlers(&handlers);

    REQUIRE(eng.load_spec_from_tree("static_builtin", tree, err) == Engine::LoadResult::kOk);
    REQUIRE(eng.has_automation("static_builtin"));

    std::vector<std::uint8_t> payload;
    append_tag(payload, 1, 0);
    append_varint(payload, 1);
    eng.on_message(1, payload.data(), payload.size());
    eng.tick();
    CHECK(handlers.calls["on_press"] == 1);
}

TEST_CASE("load_spec with corrupt data returns kDecodeFailed") {
    Engine eng;
    std::string err;
    std::vector<std::uint8_t> garbage = {0xFF, 0xFE, 0xFD, 0xFC};
    CHECK(eng.load_spec("bad", garbage.data(), garbage.size(), err) ==
          Engine::LoadResult::kDecodeFailed);
    CHECK_FALSE(eng.has_automation("bad"));
}

TEST_CASE("load after unload reuses name") {
    auto spec_a = make_minimal_spec(10);
    auto spec_b = make_minimal_spec(20);

    Engine eng;
    std::string err;
    REQUIRE(eng.load_spec("x", spec_a.data(), spec_a.size(), err) == Engine::LoadResult::kOk);
    REQUIRE(eng.active_spec("x")->spec.root_msg_id == 10);

    REQUIRE(eng.unload("x"));
    REQUIRE_FALSE(eng.has_automation("x"));

    REQUIRE(eng.load_spec("x", spec_b.data(), spec_b.size(), err) == Engine::LoadResult::kOk);
    CHECK(eng.active_spec("x")->spec.root_msg_id == 20);
    CHECK(eng.automation_names().size() == 1);
}

TEST_CASE("resume on non-paused automation returns true") {
    auto spec = make_minimal_spec(1);
    Engine eng;
    std::string err;
    REQUIRE(eng.load_spec("x", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);
    CHECK_FALSE(eng.is_paused("x"));
    CHECK(eng.resume("x") == true);
    CHECK_FALSE(eng.is_paused("x"));
}

TEST_CASE("StateTree merge_message preserves existing fields") {
    StateTree tree;

    Value msg1 = Value::Message({{1, Value::Bool(true)}, {2, Value::Int64(42)}});
    tree.merge_message(std::move(msg1));

    REQUIRE(tree.get_at_path({1}) != nullptr);
    CHECK(tree.get_at_path({1})->b == true);
    REQUIRE(tree.get_at_path({2}) != nullptr);
    CHECK(tree.get_at_path({2})->i64 == 42);

    // Merge a second message that only sets field 3 — field 1 and 2 should survive
    Value msg2 = Value::Message({{3, Value::Bool(false)}});
    tree.merge_message(std::move(msg2));

    REQUIRE(tree.get_at_path({1}) != nullptr);
    CHECK(tree.get_at_path({1})->b == true);
    REQUIRE(tree.get_at_path({2}) != nullptr);
    CHECK(tree.get_at_path({2})->i64 == 42);
    REQUIRE(tree.get_at_path({3}) != nullptr);
    CHECK(tree.get_at_path({3})->b == false);
}
