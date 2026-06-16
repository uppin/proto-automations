#include <catch2/catch_test_macros.hpp>

#include "proto_automations/action_runtime.hpp"
#include "proto_automations/engine.hpp"

#include "test_helpers.hpp"

#include <cstring>
#include <initializer_list>

using namespace proto_automations;
using namespace proto_automations::test;

namespace {

// Root message with a single field at tag 1, so specs validate and FIELD_REF{1} resolves.
void one_field_msg(proto_automations_AutomationSpec& s, proto_automations_ScalarKind kind) {
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].name = strdup("Root");
    s.messages[0].fields =
        pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].kind = kind;
    s.messages[0].fields[0].name = strdup("f");
    s.root_msg_id = 1;
}

void set_children(proto_automations_BtNode& node, std::initializer_list<std::uint32_t> kids) {
    node.child_indices = pb_alloc<std::uint32_t>(node.child_indices_count,
                                                 static_cast<pb_size_t>(kids.size()));
    pb_size_t i = 0;
    for (auto k : kids)
        node.child_indices[i++] = k;
}

proto_automations_BtNode* alloc_nodes(proto_automations_BehaviorTree& bt, pb_size_t n) {
    bt.nodes = pb_alloc<proto_automations_BtNode>(bt.nodes_count, n);
    return bt.nodes;
}

proto_automations_BehaviorTree& alloc_one_tree(proto_automations_AutomationSpec& s) {
    s.behavior_trees = pb_alloc<proto_automations_BehaviorTree>(s.behavior_trees_count, 1);
    return s.behavior_trees[0];
}

std::vector<std::uint8_t> make_double_payload(std::uint32_t tag, double v) {
    std::vector<std::uint8_t> o;
    append_tag(o, tag, 1); // wire type 1 = 64-bit
    std::uint64_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    for (int i = 0; i < 8; ++i) {
        o.push_back(static_cast<std::uint8_t>(bits & 0xFF));
        bits >>= 8;
    }
    return o;
}

constexpr std::uint32_t kMission = 100;
constexpr std::uint32_t kRtl = 200;

} // namespace

TEST_CASE("Reactive root preempts a running action when a higher-priority guard fires") {
    SpecGuard sg;
    auto& s = sg.spec;
    one_field_msg(s, proto_automations_ScalarKind_SCALAR_KIND_BOOL);

    // expr[0] = FIELD_REF{1}  (battery_low)
    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 1);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<std::uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = 1;

    // ReactiveFallback[ ReactiveSequence[Condition(battery_low), Action(RTL)], Action(mission) ]
    auto& bt = alloc_one_tree(s);
    bt.root_index = 0;
    auto* n = alloc_nodes(bt, 5);
    n[0].kind = proto_automations_BtNodeKind_BT_NODE_KIND_REACTIVE_FALLBACK;
    set_children(n[0], {1, 4});
    n[1].kind = proto_automations_BtNodeKind_BT_NODE_KIND_REACTIVE_SEQUENCE;
    set_children(n[1], {2, 3});
    n[2].kind = proto_automations_BtNodeKind_BT_NODE_KIND_CONDITION;
    n[2].condition_root = 0;
    n[3].kind = proto_automations_BtNodeKind_BT_NODE_KIND_ACTION;
    n[3].action_id = kRtl;
    n[4].kind = proto_automations_BtNodeKind_BT_NODE_KIND_ACTION;
    n[4].action_id = kMission;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    FakeClock clk;
    FakeActionRuntime rt;
    rt.status[kMission] = NodeStatus::kRunning;
    rt.status[kRtl] = NodeStatus::kRunning;

    Engine eng;
    eng.set_clock(&clk);
    eng.set_action_runtime(&rt);

    std::string err;
    REQUIRE(eng.load_spec("a", blob.data(), blob.size(), err) == Engine::LoadResult::kOk);

    // Battery OK: mission runs, nothing halted.
    eng.tick();
    CHECK(rt.invocations(kMission) >= 1);
    CHECK(rt.halt_calls[kMission] == 0);

    // Battery low: higher-priority branch preempts the running mission.
    eng.set_value({1}, Value::Bool(true));
    eng.tick();
    CHECK(rt.halt_calls[kMission] >= 1);
    CHECK(rt.invocations(kRtl) >= 1);
}

TEST_CASE("Memory sequence resumes a multi-step mission across ticks") {
    constexpr std::uint32_t kArm = 101, kTakeoff = 102, kWaypoint = 103;

    SpecGuard sg;
    auto& s = sg.spec;
    one_field_msg(s, proto_automations_ScalarKind_SCALAR_KIND_BOOL);

    auto& bt = alloc_one_tree(s);
    bt.root_index = 0;
    auto* n = alloc_nodes(bt, 4);
    n[0].kind = proto_automations_BtNodeKind_BT_NODE_KIND_SEQUENCE;
    set_children(n[0], {1, 2, 3});
    n[1].kind = proto_automations_BtNodeKind_BT_NODE_KIND_ACTION;
    n[1].action_id = kArm;
    n[2].kind = proto_automations_BtNodeKind_BT_NODE_KIND_ACTION;
    n[2].action_id = kTakeoff;
    n[3].kind = proto_automations_BtNodeKind_BT_NODE_KIND_ACTION;
    n[3].action_id = kWaypoint;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    FakeClock clk;
    FakeActionRuntime rt;
    rt.status[kArm] = NodeStatus::kSuccess;
    rt.status[kTakeoff] = NodeStatus::kRunning;
    rt.status[kWaypoint] = NodeStatus::kRunning;

    Engine eng;
    eng.set_clock(&clk);
    eng.set_action_runtime(&rt);

    std::string err;
    REQUIRE(eng.load_spec("a", blob.data(), blob.size(), err) == Engine::LoadResult::kOk);

    eng.tick(); // arm SUCCESS -> takeoff RUNNING (cursor at takeoff)
    eng.tick(); // memory: resumes at takeoff, must NOT re-tick arm
    CHECK(rt.invocations(kArm) == 1);
    CHECK(rt.invocations(kTakeoff) == 2);

    rt.status[kTakeoff] = NodeStatus::kSuccess;
    eng.tick(); // takeoff SUCCESS -> advance to waypoint
    CHECK(rt.invocations(kArm) == 1);
    CHECK(rt.invocations(kWaypoint) >= 1);
}

TEST_CASE("Behavior-tree condition leaf reuses the existing expression DAG") {
    constexpr std::uint32_t kMarker = 104;

    SpecGuard sg;
    auto& s = sg.spec;
    one_field_msg(s, proto_automations_ScalarKind_SCALAR_KIND_DOUBLE);

    // expr: FIELD_REF{1} >= CONST(10)
    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 3);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<std::uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = 1;
    s.expr_nodes[1].kind = proto_automations_ExprKind_EXPR_KIND_CONST;
    s.expr_nodes[1].has_const_value = true;
    s.expr_nodes[1].const_value.which_kind = proto_automations_ScalarConst_v_double_tag;
    s.expr_nodes[1].const_value.kind.v_double = 10.0;
    s.expr_nodes[2].kind = proto_automations_ExprKind_EXPR_KIND_CMP;
    s.expr_nodes[2].cmp_op = proto_automations_CmpOp_CMP_OP_GE;
    s.expr_nodes[2].child_indices =
        pb_alloc<std::uint32_t>(s.expr_nodes[2].child_indices_count, 2);
    s.expr_nodes[2].child_indices[0] = 0;
    s.expr_nodes[2].child_indices[1] = 1;

    // Sequence[Condition(expr 2), Action(marker)]
    auto& bt = alloc_one_tree(s);
    bt.root_index = 0;
    auto* n = alloc_nodes(bt, 3);
    n[0].kind = proto_automations_BtNodeKind_BT_NODE_KIND_SEQUENCE;
    set_children(n[0], {1, 2});
    n[1].kind = proto_automations_BtNodeKind_BT_NODE_KIND_CONDITION;
    n[1].condition_root = 2;
    n[2].kind = proto_automations_BtNodeKind_BT_NODE_KIND_ACTION;
    n[2].action_id = kMarker;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    FakeClock clk;
    FakeActionRuntime rt;
    rt.status[kMarker] = NodeStatus::kSuccess;

    Engine eng;
    eng.set_clock(&clk);
    eng.set_action_runtime(&rt);

    std::string err;
    REQUIRE(eng.load_spec("a", blob.data(), blob.size(), err) == Engine::LoadResult::kOk);

    auto low = make_double_payload(1, 5.0);
    eng.on_message(1, low.data(), low.size());
    eng.tick(); // condition false -> action not reached
    CHECK(rt.invocations(kMarker) == 0);

    auto high = make_double_payload(1, 15.0);
    eng.on_message(1, high.data(), high.size());
    eng.tick(); // condition true -> action ticked
    CHECK(rt.invocations(kMarker) >= 1);
}

TEST_CASE("Parallel aborts siblings when the failure threshold is met") {
    constexpr std::uint32_t kMon1 = 105, kMon2 = 106, kMission2 = 107;

    SpecGuard sg;
    auto& s = sg.spec;
    one_field_msg(s, proto_automations_ScalarKind_SCALAR_KIND_BOOL);

    auto& bt = alloc_one_tree(s);
    bt.root_index = 0;
    auto* n = alloc_nodes(bt, 4);
    n[0].kind = proto_automations_BtNodeKind_BT_NODE_KIND_PARALLEL;
    n[0].success_threshold = 3;
    n[0].failure_threshold = 1;
    set_children(n[0], {1, 2, 3});
    n[1].kind = proto_automations_BtNodeKind_BT_NODE_KIND_ACTION;
    n[1].action_id = kMon1;
    n[2].kind = proto_automations_BtNodeKind_BT_NODE_KIND_ACTION;
    n[2].action_id = kMon2;
    n[3].kind = proto_automations_BtNodeKind_BT_NODE_KIND_ACTION;
    n[3].action_id = kMission2;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    FakeClock clk;
    FakeActionRuntime rt;
    rt.status[kMon1] = NodeStatus::kRunning;
    rt.status[kMon2] = NodeStatus::kFailure;
    rt.status[kMission2] = NodeStatus::kRunning;

    Engine eng;
    eng.set_clock(&clk);
    eng.set_action_runtime(&rt);

    std::string err;
    REQUIRE(eng.load_spec("a", blob.data(), blob.size(), err) == Engine::LoadResult::kOk);

    eng.tick(); // mon2 fails -> parallel fails -> unfinished siblings halted
    CHECK(rt.halt_calls[kMon1] >= 1);
    CHECK(rt.halt_calls[kMission2] >= 1);
}

TEST_CASE("Unloading an automation halts its in-flight actions") {
    constexpr std::uint32_t kFlying = 108;

    SpecGuard sg;
    auto& s = sg.spec;
    one_field_msg(s, proto_automations_ScalarKind_SCALAR_KIND_BOOL);

    auto& bt = alloc_one_tree(s);
    bt.root_index = 0;
    auto* n = alloc_nodes(bt, 1);
    n[0].kind = proto_automations_BtNodeKind_BT_NODE_KIND_ACTION;
    n[0].action_id = kFlying;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    FakeClock clk;
    FakeActionRuntime rt;
    rt.status[kFlying] = NodeStatus::kRunning;

    Engine eng;
    eng.set_clock(&clk);
    eng.set_action_runtime(&rt);

    std::string err;
    REQUIRE(eng.load_spec("a", blob.data(), blob.size(), err) == Engine::LoadResult::kOk);

    eng.tick();
    REQUIRE(rt.invocations(kFlying) >= 1);

    REQUIRE(eng.unload("a"));
    CHECK(rt.halt_calls[kFlying] >= 1);
}

TEST_CASE("Behavior-tree spec round-trips and rejects malformed pools") {
    FakeClock clk;
    Engine eng;
    eng.set_clock(&clk);
    std::string err;

    // Well-formed: Sequence[Action] -> kOk
    {
        SpecGuard sg;
        auto& s = sg.spec;
        one_field_msg(s, proto_automations_ScalarKind_SCALAR_KIND_BOOL);
        auto& bt = alloc_one_tree(s);
        bt.root_index = 0;
        auto* n = alloc_nodes(bt, 2);
        n[0].kind = proto_automations_BtNodeKind_BT_NODE_KIND_SEQUENCE;
        set_children(n[0], {1});
        n[1].kind = proto_automations_BtNodeKind_BT_NODE_KIND_ACTION;
        n[1].action_id = 1;
        std::vector<std::uint8_t> blob;
        REQUIRE(encode_spec(s, blob));
        CHECK(eng.load_spec("ok", blob.data(), blob.size(), err) == Engine::LoadResult::kOk);
    }

    // Child index out of range -> kValidateFailed
    {
        SpecGuard sg;
        auto& s = sg.spec;
        one_field_msg(s, proto_automations_ScalarKind_SCALAR_KIND_BOOL);
        auto& bt = alloc_one_tree(s);
        bt.root_index = 0;
        auto* n = alloc_nodes(bt, 1);
        n[0].kind = proto_automations_BtNodeKind_BT_NODE_KIND_SEQUENCE;
        set_children(n[0], {5}); // out of range
        std::vector<std::uint8_t> blob;
        REQUIRE(encode_spec(s, blob));
        CHECK(eng.load_spec("bad1", blob.data(), blob.size(), err) ==
              Engine::LoadResult::kValidateFailed);
    }

    // Parallel threshold > child count -> kValidateFailed
    {
        SpecGuard sg;
        auto& s = sg.spec;
        one_field_msg(s, proto_automations_ScalarKind_SCALAR_KIND_BOOL);
        auto& bt = alloc_one_tree(s);
        bt.root_index = 0;
        auto* n = alloc_nodes(bt, 2);
        n[0].kind = proto_automations_BtNodeKind_BT_NODE_KIND_PARALLEL;
        n[0].success_threshold = 5; // > 1 child
        n[0].failure_threshold = 1;
        set_children(n[0], {1});
        n[1].kind = proto_automations_BtNodeKind_BT_NODE_KIND_ACTION;
        n[1].action_id = 1;
        std::vector<std::uint8_t> blob;
        REQUIRE(encode_spec(s, blob));
        CHECK(eng.load_spec("bad2", blob.data(), blob.size(), err) ==
              Engine::LoadResult::kValidateFailed);
    }
}

TEST_CASE("Action result is written to the blackboard via the engine") {
    constexpr std::uint32_t kCompute = 300;

    SpecGuard sg;
    auto& s = sg.spec;
    one_field_msg(s, proto_automations_ScalarKind_SCALAR_KIND_BOOL);

    auto& bt = alloc_one_tree(s);
    bt.root_index = 0;
    auto* n = alloc_nodes(bt, 1);
    n[0].kind = proto_automations_BtNodeKind_BT_NODE_KIND_ACTION;
    n[0].action_id = kCompute;
    n[0].result_path = pb_alloc<std::uint32_t>(n[0].result_path_count, 1);
    n[0].result_path[0] = 7;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    FakeClock clk;
    FakeActionRuntime rt;
    rt.status[kCompute] = NodeStatus::kSuccess;
    rt.results[kCompute] = Value::Double(42.0);

    Engine eng;
    eng.set_clock(&clk);
    eng.set_action_runtime(&rt);

    std::string err;
    REQUIRE(eng.load_spec("a", blob.data(), blob.size(), err) == Engine::LoadResult::kOk);

    eng.tick();
    const Value* out = eng.state().get_at_path({7});
    REQUIRE(out != nullptr);
    CHECK(out->as_number() == 42.0);
}

TEST_CASE("Inverter decorator flips a guard through the engine") {
    constexpr std::uint32_t kAct = 301;

    SpecGuard sg;
    auto& s = sg.spec;
    one_field_msg(s, proto_automations_ScalarKind_SCALAR_KIND_BOOL);

    // expr[0] = FIELD_REF{1}
    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 1);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<std::uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = 1;

    // Sequence[ Inverter[ Condition(flag) ], Action ]
    auto& bt = alloc_one_tree(s);
    bt.root_index = 0;
    auto* n = alloc_nodes(bt, 4);
    n[0].kind = proto_automations_BtNodeKind_BT_NODE_KIND_SEQUENCE;
    set_children(n[0], {1, 3});
    n[1].kind = proto_automations_BtNodeKind_BT_NODE_KIND_INVERTER;
    set_children(n[1], {2});
    n[2].kind = proto_automations_BtNodeKind_BT_NODE_KIND_CONDITION;
    n[2].condition_root = 0;
    n[3].kind = proto_automations_BtNodeKind_BT_NODE_KIND_ACTION;
    n[3].action_id = kAct;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    FakeClock clk;
    FakeActionRuntime rt;
    rt.status[kAct] = NodeStatus::kSuccess;

    Engine eng;
    eng.set_clock(&clk);
    eng.set_action_runtime(&rt);

    std::string err;
    REQUIRE(eng.load_spec("a", blob.data(), blob.size(), err) == Engine::LoadResult::kOk);

    // flag false -> Condition FAILURE -> Inverter SUCCESS -> action runs
    eng.tick();
    CHECK(rt.invocations(kAct) >= 1);

    // flag true -> Condition SUCCESS -> Inverter FAILURE -> action gated out
    const int before = rt.invocations(kAct);
    eng.set_value({1}, Value::Bool(true));
    eng.tick();
    CHECK(rt.invocations(kAct) == before);
}
