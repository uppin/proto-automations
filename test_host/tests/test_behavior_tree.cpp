#include <catch2/catch_test_macros.hpp>

#include "proto_automations/action_runtime.hpp"
#include "proto_automations/behavior_tree.hpp"
#include "proto_automations/evaluator.hpp"
#include "proto_automations/loaded_spec.hpp"
#include "proto_automations/state_tree.hpp"

#include "test_helpers.hpp"

#include <deque>
#include <memory>
#include <vector>

using namespace proto_automations;
using namespace proto_automations::test;

namespace {

// Leaf test double: returns a scriptable status and records tick/halt calls.
struct StubLeaf final : BehaviorNode {
    NodeStatus status = NodeStatus::kSuccess;
    int ticks = 0;
    int halts = 0;
    explicit StubLeaf(NodeStatus s = NodeStatus::kSuccess) : status(s) {}
    NodeStatus tick(BtContext&) override {
        ++ticks;
        return status;
    }
    void halt(BtContext&) override { ++halts; }
};

BtContext null_ctx() { return BtContext{}; }

template <typename Composite>
StubLeaf* add_stub(Composite& c, NodeStatus s) {
    auto leaf = std::make_unique<StubLeaf>(s);
    StubLeaf* raw = leaf.get();
    c.add_child(std::move(leaf));
    return raw;
}

// Builds a bare wire BehaviorTree with stable backing storage for build_tree tests.
struct WireBuilder {
    std::deque<std::vector<std::uint32_t>> kid_storage;
    std::vector<proto_automations_BtNode> nodes;
    proto_automations_BehaviorTree bt = proto_automations_BehaviorTree_init_zero;

    int add(proto_automations_BtNodeKind kind, std::vector<std::uint32_t> kids = {},
            std::uint32_t success_thr = 0, std::uint32_t failure_thr = 0) {
        proto_automations_BtNode n = proto_automations_BtNode_init_zero;
        n.kind = kind;
        kid_storage.push_back(std::move(kids));
        auto& back = kid_storage.back();
        n.child_indices = back.empty() ? nullptr : back.data();
        n.child_indices_count = static_cast<pb_size_t>(back.size());
        n.success_threshold = success_thr;
        n.failure_threshold = failure_thr;
        nodes.push_back(n);
        return static_cast<int>(nodes.size()) - 1;
    }
    proto_automations_BehaviorTree& finish(std::uint32_t root = 0) {
        bt.nodes = nodes.data();
        bt.nodes_count = static_cast<pb_size_t>(nodes.size());
        bt.root_index = root;
        return bt;
    }
};

constexpr auto kSeq = proto_automations_BtNodeKind_BT_NODE_KIND_SEQUENCE;
constexpr auto kParallel = proto_automations_BtNodeKind_BT_NODE_KIND_PARALLEL;
constexpr auto kAction = proto_automations_BtNodeKind_BT_NODE_KIND_ACTION;
constexpr auto kInverter = proto_automations_BtNodeKind_BT_NODE_KIND_INVERTER;
constexpr auto kRetry = proto_automations_BtNodeKind_BT_NODE_KIND_RETRY;
constexpr auto kTimeout = proto_automations_BtNodeKind_BT_NODE_KIND_TIMEOUT;

} // namespace

TEST_CASE("BehaviorNode contract: stub returns status and records halt") {
    StubLeaf leaf(NodeStatus::kRunning);
    BtContext ctx = null_ctx();
    CHECK(leaf.tick(ctx) == NodeStatus::kRunning);
    CHECK(leaf.ticks == 1);
    leaf.halt(ctx);
    CHECK(leaf.halts == 1);
}

TEST_CASE("SequenceNode (memory) semantics") {
    BtContext ctx = null_ctx();

    SECTION("all children succeed -> SUCCESS") {
        SequenceNode seq;
        add_stub(seq, NodeStatus::kSuccess);
        add_stub(seq, NodeStatus::kSuccess);
        CHECK(seq.tick(ctx) == NodeStatus::kSuccess);
    }

    SECTION("first failure -> FAILURE and later children not ticked") {
        SequenceNode seq;
        add_stub(seq, NodeStatus::kSuccess);
        add_stub(seq, NodeStatus::kFailure);
        StubLeaf* third = add_stub(seq, NodeStatus::kSuccess);
        CHECK(seq.tick(ctx) == NodeStatus::kFailure);
        CHECK(third->ticks == 0);
    }

    SECTION("running child retains cursor; completed child not re-ticked") {
        SequenceNode seq;
        StubLeaf* first = add_stub(seq, NodeStatus::kSuccess);
        StubLeaf* second = add_stub(seq, NodeStatus::kRunning);

        CHECK(seq.tick(ctx) == NodeStatus::kRunning);
        CHECK(first->ticks == 1);
        CHECK(second->ticks == 1);

        CHECK(seq.tick(ctx) == NodeStatus::kRunning);
        CHECK(first->ticks == 1); // memory: not re-ticked
        CHECK(second->ticks == 2);

        second->status = NodeStatus::kSuccess;
        CHECK(seq.tick(ctx) == NodeStatus::kSuccess);
        CHECK(first->ticks == 1);
    }

    SECTION("resets after completion") {
        SequenceNode seq;
        StubLeaf* first = add_stub(seq, NodeStatus::kSuccess);
        add_stub(seq, NodeStatus::kSuccess);
        CHECK(seq.tick(ctx) == NodeStatus::kSuccess);
        CHECK(seq.tick(ctx) == NodeStatus::kSuccess);
        CHECK(first->ticks == 2); // started over
    }
}

TEST_CASE("ReactiveSequenceNode semantics") {
    BtContext ctx = null_ctx();

    SECTION("re-ticks from the first child every tick") {
        ReactiveSequenceNode seq;
        StubLeaf* first = add_stub(seq, NodeStatus::kSuccess);
        StubLeaf* second = add_stub(seq, NodeStatus::kRunning);
        CHECK(seq.tick(ctx) == NodeStatus::kRunning);
        CHECK(seq.tick(ctx) == NodeStatus::kRunning);
        CHECK(first->ticks == 2); // reactive: re-evaluated each tick
        CHECK(second->ticks == 2);
    }

    SECTION("a prior child flipping to FAILURE halts the running child") {
        ReactiveSequenceNode seq;
        StubLeaf* guard = add_stub(seq, NodeStatus::kSuccess);
        StubLeaf* action = add_stub(seq, NodeStatus::kRunning);
        CHECK(seq.tick(ctx) == NodeStatus::kRunning);

        guard->status = NodeStatus::kFailure;
        CHECK(seq.tick(ctx) == NodeStatus::kFailure);
        CHECK(action->halts >= 1);
    }
}

TEST_CASE("FallbackNode (memory) semantics") {
    BtContext ctx = null_ctx();

    SECTION("first success -> SUCCESS and later children not ticked") {
        FallbackNode fb;
        add_stub(fb, NodeStatus::kSuccess);
        StubLeaf* second = add_stub(fb, NodeStatus::kSuccess);
        CHECK(fb.tick(ctx) == NodeStatus::kSuccess);
        CHECK(second->ticks == 0);
    }

    SECTION("all fail -> FAILURE") {
        FallbackNode fb;
        add_stub(fb, NodeStatus::kFailure);
        add_stub(fb, NodeStatus::kFailure);
        CHECK(fb.tick(ctx) == NodeStatus::kFailure);
    }

    SECTION("running child retains cursor; prior failed child not re-ticked") {
        FallbackNode fb;
        StubLeaf* first = add_stub(fb, NodeStatus::kFailure);
        StubLeaf* second = add_stub(fb, NodeStatus::kRunning);
        CHECK(fb.tick(ctx) == NodeStatus::kRunning);
        CHECK(fb.tick(ctx) == NodeStatus::kRunning);
        CHECK(first->ticks == 1); // memory
        CHECK(second->ticks == 2);
    }
}

TEST_CASE("ReactiveFallbackNode preemption semantics") {
    BtContext ctx = null_ctx();

    ReactiveFallbackNode fb;
    StubLeaf* high = add_stub(fb, NodeStatus::kFailure);
    StubLeaf* low = add_stub(fb, NodeStatus::kRunning);

    CHECK(fb.tick(ctx) == NodeStatus::kRunning);
    CHECK(low->ticks == 1);

    high->status = NodeStatus::kSuccess; // higher-priority branch becomes available
    CHECK(fb.tick(ctx) == NodeStatus::kSuccess);
    CHECK(low->halts >= 1); // lower-priority running child preempted
}

TEST_CASE("ParallelNode threshold semantics") {
    BtContext ctx = null_ctx();

    SECTION("success threshold met -> SUCCESS and unfinished children halted") {
        ParallelNode par(2, 3);
        add_stub(par, NodeStatus::kSuccess);
        add_stub(par, NodeStatus::kSuccess);
        StubLeaf* running = add_stub(par, NodeStatus::kRunning);
        CHECK(par.tick(ctx) == NodeStatus::kSuccess);
        CHECK(running->halts >= 1);
    }

    SECTION("failure threshold met -> FAILURE and unfinished children halted") {
        ParallelNode par(3, 1);
        add_stub(par, NodeStatus::kFailure);
        StubLeaf* r1 = add_stub(par, NodeStatus::kRunning);
        StubLeaf* r2 = add_stub(par, NodeStatus::kRunning);
        CHECK(par.tick(ctx) == NodeStatus::kFailure);
        CHECK(r1->halts >= 1);
        CHECK(r2->halts >= 1);
    }

    SECTION("completed children are not re-ticked within a run") {
        ParallelNode par(3, 3);
        StubLeaf* done = add_stub(par, NodeStatus::kSuccess);
        StubLeaf* a = add_stub(par, NodeStatus::kRunning);
        StubLeaf* b = add_stub(par, NodeStatus::kRunning);
        CHECK(par.tick(ctx) == NodeStatus::kRunning);
        CHECK(par.tick(ctx) == NodeStatus::kRunning);
        CHECK(done->ticks == 1); // succeeded child not re-ticked
        CHECK(a->ticks == 2);
        CHECK(b->ticks == 2);

        a->status = NodeStatus::kSuccess;
        b->status = NodeStatus::kSuccess;
        CHECK(par.tick(ctx) == NodeStatus::kSuccess);
    }
}

TEST_CASE("ConditionNode evaluates an expression-pool node") {
    LoadedSpec ls;
    ls.spec.messages = pb_alloc<proto_automations_MessageDescriptor>(ls.spec.messages_count, 1);
    ls.spec.messages[0].id = 1;
    ls.spec.messages[0].fields =
        pb_alloc<proto_automations_FieldDescriptor>(ls.spec.messages[0].fields_count, 1);
    ls.spec.messages[0].fields[0].tag = 1;
    ls.spec.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    ls.spec.root_msg_id = 1;
    ls.spec.expr_nodes = pb_alloc<proto_automations_ExprNode>(ls.spec.expr_nodes_count, 1);
    ls.spec.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    ls.spec.expr_nodes[0].field_path =
        pb_alloc<std::uint32_t>(ls.spec.expr_nodes[0].field_path_count, 1);
    ls.spec.expr_nodes[0].field_path[0] = 1;
    ls.spec_owns_pb_heap_ = true;
    ls.rebuild_named_map();
    ls.rebuild_decoder_table();

    ExprEvaluator ev;
    ev.reset(1);
    StateTree st;

    BtContext ctx = null_ctx();
    ctx.state = &st;
    ctx.spec = &ls;
    ctx.expr = &ev;

    ConditionNode cond(0);
    CHECK(cond.tick(ctx) == NodeStatus::kFailure); // missing field -> false

    st.set_at_path({1}, Value::Bool(true));
    CHECK(cond.tick(ctx) == NodeStatus::kSuccess);
}

TEST_CASE("ActionNode lifecycle: start then tick, cancel only while running") {
    FakeActionRuntime rt;
    BtContext ctx = null_ctx();
    ctx.actions = &rt;

    SECTION("first tick starts, later ticks run, halt cancels idempotently") {
        rt.status[42] = NodeStatus::kRunning;
        ActionNode a(7, 42, {}, {});
        CHECK(a.tick(ctx) == NodeStatus::kRunning);
        CHECK(rt.start_calls[42] == 1);
        CHECK(rt.tick_calls[42] == 0);

        CHECK(a.tick(ctx) == NodeStatus::kRunning);
        CHECK(rt.start_calls[42] == 1); // not started again
        CHECK(rt.tick_calls[42] == 1);

        a.halt(ctx);
        CHECK(rt.halt_calls[42] == 1);
        a.halt(ctx); // idempotent: no longer running
        CHECK(rt.halt_calls[42] == 1);
    }

    SECTION("a completed action is not halted") {
        rt.status[43] = NodeStatus::kSuccess;
        ActionNode a(1, 43, {}, {});
        CHECK(a.tick(ctx) == NodeStatus::kSuccess);
        a.halt(ctx);
        CHECK(rt.halt_calls[43] == 0);
    }
}

TEST_CASE("ActionNode evaluates arg expressions and writes its result to the blackboard") {
    LoadedSpec ls;
    ls.spec.messages = pb_alloc<proto_automations_MessageDescriptor>(ls.spec.messages_count, 1);
    ls.spec.messages[0].id = 1;
    ls.spec.messages[0].fields =
        pb_alloc<proto_automations_FieldDescriptor>(ls.spec.messages[0].fields_count, 1);
    ls.spec.messages[0].fields[0].tag = 1;
    ls.spec.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_DOUBLE;
    ls.spec.root_msg_id = 1;
    ls.spec.expr_nodes = pb_alloc<proto_automations_ExprNode>(ls.spec.expr_nodes_count, 1);
    ls.spec.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    ls.spec.expr_nodes[0].field_path =
        pb_alloc<std::uint32_t>(ls.spec.expr_nodes[0].field_path_count, 1);
    ls.spec.expr_nodes[0].field_path[0] = 1;
    ls.spec_owns_pb_heap_ = true;
    ls.rebuild_named_map();
    ls.rebuild_decoder_table();

    ExprEvaluator ev;
    ev.reset(1);
    StateTree st;
    st.set_at_path({1}, Value::Double(42.0));

    FakeActionRuntime rt;
    rt.status[5] = NodeStatus::kSuccess;
    rt.results[5] = Value::Double(7.0);

    BtContext ctx = null_ctx();
    ctx.state = &st;
    ctx.spec = &ls;
    ctx.expr = &ev;
    ctx.actions = &rt;

    ActionNode a(0, 5, /*arg_exprs*/ {0}, /*result_path*/ {9});
    CHECK(a.tick(ctx) == NodeStatus::kSuccess);

    REQUIRE(rt.last_args[5].size() == 1);
    CHECK(rt.last_args[5][0].as_number() == 42.0); // arg evaluated from the blackboard

    const Value* out = st.get_at_path({9});
    REQUIRE(out != nullptr);
    CHECK(out->as_number() == 7.0); // result written back
}

TEST_CASE("InverterNode flips terminal status and passes RUNNING") {
    BtContext ctx = null_ctx();
    {
        InverterNode d;
        add_stub(d, NodeStatus::kSuccess);
        CHECK(d.tick(ctx) == NodeStatus::kFailure);
    }
    {
        InverterNode d;
        add_stub(d, NodeStatus::kFailure);
        CHECK(d.tick(ctx) == NodeStatus::kSuccess);
    }
    {
        InverterNode d;
        add_stub(d, NodeStatus::kRunning);
        CHECK(d.tick(ctx) == NodeStatus::kRunning);
    }
}

TEST_CASE("RetryNode re-runs a failing child up to N attempts") {
    BtContext ctx = null_ctx();

    SECTION("exhausts attempts then fails") {
        RetryNode d(3);
        StubLeaf* child = add_stub(d, NodeStatus::kFailure);
        CHECK(d.tick(ctx) == NodeStatus::kRunning);
        CHECK(d.tick(ctx) == NodeStatus::kRunning);
        CHECK(d.tick(ctx) == NodeStatus::kFailure);
        CHECK(child->ticks == 3);
    }

    SECTION("a succeeding child passes through immediately") {
        RetryNode d(3);
        add_stub(d, NodeStatus::kSuccess);
        CHECK(d.tick(ctx) == NodeStatus::kSuccess);
    }
}

TEST_CASE("RepeatNode re-runs a succeeding child up to N times") {
    BtContext ctx = null_ctx();
    RepeatNode d(3);
    StubLeaf* child = add_stub(d, NodeStatus::kSuccess);
    CHECK(d.tick(ctx) == NodeStatus::kRunning);
    CHECK(d.tick(ctx) == NodeStatus::kRunning);
    CHECK(d.tick(ctx) == NodeStatus::kSuccess);
    CHECK(child->ticks == 3);

    RepeatNode aborts(3);
    add_stub(aborts, NodeStatus::kFailure);
    CHECK(aborts.tick(ctx) == NodeStatus::kFailure);
}

TEST_CASE("TimeoutNode fails and halts the child past the deadline") {
    BtContext ctx = null_ctx();
    TimeoutNode d(100);
    StubLeaf* child = add_stub(d, NodeStatus::kRunning);

    ctx.now_ms = 0;
    CHECK(d.tick(ctx) == NodeStatus::kRunning);
    ctx.now_ms = 50;
    CHECK(d.tick(ctx) == NodeStatus::kRunning);
    ctx.now_ms = 100;
    CHECK(d.tick(ctx) == NodeStatus::kFailure);
    CHECK(child->halts >= 1);
}

TEST_CASE("ForceResultNode maps terminal status and passes RUNNING") {
    BtContext ctx = null_ctx();
    {
        ForceResultNode d(NodeStatus::kSuccess);
        add_stub(d, NodeStatus::kFailure);
        CHECK(d.tick(ctx) == NodeStatus::kSuccess);
    }
    {
        ForceResultNode d(NodeStatus::kFailure);
        add_stub(d, NodeStatus::kSuccess);
        CHECK(d.tick(ctx) == NodeStatus::kFailure);
    }
    {
        ForceResultNode d(NodeStatus::kSuccess);
        add_stub(d, NodeStatus::kRunning);
        CHECK(d.tick(ctx) == NodeStatus::kRunning);
    }
}

TEST_CASE("Distinct action instances of the same id get distinct handles") {
    WireBuilder w;
    w.add(kSeq, {1, 2});
    int a1 = w.add(kAction);
    int a2 = w.add(kAction);
    w.nodes[a1].action_id = 5;
    w.nodes[a2].action_id = 5;

    std::string err;
    auto runner = build_tree(w.finish(0), err);
    REQUIRE(runner != nullptr);

    FakeActionRuntime rt;
    rt.status[5] = NodeStatus::kSuccess;
    BtContext ctx = null_ctx();
    ctx.actions = &rt;
    runner->tick(ctx);

    CHECK(rt.handles[5].size() == 2);
}

TEST_CASE("Halt propagates through nested composites to the deepest running leaf") {
    BtContext ctx = null_ctx();

    auto inner = std::make_unique<FallbackNode>();
    auto leaf = std::make_unique<StubLeaf>(NodeStatus::kRunning);
    StubLeaf* leaf_raw = leaf.get();
    inner->add_child(std::move(leaf));

    SequenceNode root;
    root.add_child(std::move(inner));

    CHECK(root.tick(ctx) == NodeStatus::kRunning);
    root.halt(ctx);
    CHECK(leaf_raw->halts >= 1);
}

TEST_CASE("Empty composite edge cases") {
    BtContext ctx = null_ctx();
    SequenceNode seq;
    CHECK(seq.tick(ctx) == NodeStatus::kSuccess);
    ParallelNode par(0, 0);
    CHECK(par.tick(ctx) == NodeStatus::kSuccess);
    FallbackNode fb;
    CHECK(fb.tick(ctx) == NodeStatus::kFailure);
}

TEST_CASE("build_tree accepts a well-formed pool and rejects malformed ones") {
    SECTION("well-formed pool builds a runner with the expected root type") {
        WireBuilder w;
        w.add(kSeq, {1});
        w.add(kAction);
        std::string err;
        auto runner = build_tree(w.finish(0), err);
        REQUIRE(runner != nullptr);
        CHECK(err.empty());
        CHECK(dynamic_cast<SequenceNode*>(runner->root()) != nullptr);
    }

    SECTION("out-of-range child index is rejected") {
        WireBuilder w;
        w.add(kSeq, {5});
        std::string err;
        CHECK(build_tree(w.finish(0), err) == nullptr);
    }

    SECTION("a cycle is rejected") {
        WireBuilder w;
        w.add(kSeq, {1});
        w.add(kSeq, {0});
        std::string err;
        CHECK(build_tree(w.finish(0), err) == nullptr);
    }

    SECTION("a node with two parents is rejected") {
        WireBuilder w;
        w.add(kSeq, {1, 2}); // node 0
        w.add(kSeq, {3});    // node 1
        w.add(kSeq, {3});    // node 2 -> both reference node 3
        w.add(kAction);      // node 3
        std::string err;
        CHECK(build_tree(w.finish(0), err) == nullptr);
    }

    SECTION("parallel threshold greater than child count is rejected") {
        WireBuilder w;
        w.add(kParallel, {1}, /*success*/ 5, /*failure*/ 1);
        w.add(kAction);
        std::string err;
        CHECK(build_tree(w.finish(0), err) == nullptr);
    }

    SECTION("a decorator without exactly one child is rejected") {
        WireBuilder w;
        w.add(kInverter, {1, 2});
        w.add(kAction);
        w.add(kAction);
        std::string err;
        CHECK(build_tree(w.finish(0), err) == nullptr);
    }

    SECTION("retry with zero attempts is rejected") {
        WireBuilder w;
        w.add(kRetry, {1}); // decorator_n defaults to 0
        w.add(kAction);
        std::string err;
        CHECK(build_tree(w.finish(0), err) == nullptr);
    }

    SECTION("timeout with zero duration is rejected") {
        WireBuilder w;
        w.add(kTimeout, {1}); // timeout_ms defaults to 0
        w.add(kAction);
        std::string err;
        CHECK(build_tree(w.finish(0), err) == nullptr);
    }

    SECTION("a well-formed decorator builds") {
        WireBuilder w;
        int r = w.add(kRetry, {1});
        w.nodes[r].decorator_n = 2;
        w.add(kAction);
        std::string err;
        auto runner = build_tree(w.finish(0), err);
        REQUIRE(runner != nullptr);
        CHECK(dynamic_cast<RetryNode*>(runner->root()) != nullptr);
    }
}
