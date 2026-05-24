#include <catch2/catch_test_macros.hpp>

#include "proto_automations/engine.hpp"
#include "proto_automations/task_queue.hpp"

#include "test_helpers.hpp"

#include <cstring>
#include <vector>

using namespace proto_automations;
using namespace proto_automations::test;

// ---------------------------------------------------------------------------
// Spy queue — records enqueued tasks for inspection
// ---------------------------------------------------------------------------

struct SpyQueue final : ITaskQueue {
    std::vector<Task> recorded;
    bool forward = true;
    InMemoryTaskQueue inner;

    void enqueue(Task task) override {
        recorded.push_back(task);
        if (forward)
            inner.enqueue(std::move(task));
    }
    bool empty() const override { return inner.empty(); }
    Task dequeue() override { return inner.dequeue(); }
};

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

static std::vector<std::uint8_t> make_set_state_spec(std::uint32_t msg_id,
                                                      std::uint32_t watch_tag,
                                                      std::uint32_t target_tag) {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = msg_id;
    s.messages[0].fields =
        pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = watch_tag;
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = msg_id;

    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 2);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = watch_tag;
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
    s.triggers[0].actions[0].kind.set_state.path[0] = target_tag;
    s.triggers[0].actions[0].kind.set_state.value_expr = 1;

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
// InMemoryTaskQueue unit tests
// ---------------------------------------------------------------------------

TEST_CASE("InMemoryTaskQueue enqueue/dequeue preserves FIFO order") {
    InMemoryTaskQueue q;

    q.enqueue(TickTask{});
    q.enqueue(SetValueTask{{5}, Value::Bool(true)});
    q.enqueue(TickTask{});

    auto t0 = q.dequeue();
    REQUIRE(std::holds_alternative<TickTask>(t0));

    auto t1 = q.dequeue();
    REQUIRE(std::holds_alternative<SetValueTask>(t1));
    auto& sv = std::get<SetValueTask>(t1);
    REQUIRE(sv.path.size() == 1);
    CHECK(sv.path[0] == 5);
    CHECK(sv.val.kind == ValueKind::kBool);
    CHECK(sv.val.b == true);

    auto t2 = q.dequeue();
    REQUIRE(std::holds_alternative<TickTask>(t2));

    CHECK(q.empty());
}

TEST_CASE("InMemoryTaskQueue empty reflects queue state") {
    InMemoryTaskQueue q;

    CHECK(q.empty());

    q.enqueue(TickTask{});
    CHECK_FALSE(q.empty());

    q.dequeue();
    CHECK(q.empty());
}

TEST_CASE("InMemoryTaskQueue handles all four task types") {
    InMemoryTaskQueue q;

    std::vector<std::uint8_t> payload = {0x08, 0x01};
    q.enqueue(MessageTask{42, payload});
    q.enqueue(SetValueTask{{1, 2}, Value::Int64(99)});
    q.enqueue(SetValuesTask{{std::make_pair(std::vector<std::uint32_t>{3}, Value::Double(3.14))}});
    q.enqueue(TickTask{});

    auto t0 = q.dequeue();
    REQUIRE(std::holds_alternative<MessageTask>(t0));
    auto& msg = std::get<MessageTask>(t0);
    CHECK(msg.msg_id == 42);
    CHECK(msg.payload == payload);

    auto t1 = q.dequeue();
    REQUIRE(std::holds_alternative<SetValueTask>(t1));
    CHECK(std::get<SetValueTask>(t1).val.i64 == 99);

    auto t2 = q.dequeue();
    REQUIRE(std::holds_alternative<SetValuesTask>(t2));
    CHECK(std::get<SetValuesTask>(t2).assignments.size() == 1);

    auto t3 = q.dequeue();
    REQUIRE(std::holds_alternative<TickTask>(t3));

    CHECK(q.empty());
}

// ---------------------------------------------------------------------------
// Acceptance tests — Engine processes work through the task queue
// ---------------------------------------------------------------------------

TEST_CASE("Engine processes on_message through task queue") {
    auto spec = make_bool_edge_spec(1, 5, "handler_a");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("a", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    auto pf = make_bool_payload(5, false);
    eng.on_message(1, pf.data(), pf.size());

    auto pt = make_bool_payload(5, true);
    eng.on_message(1, pt.data(), pt.size());

    CHECK(handlers.calls["handler_a"] == 1);

    const Value* v = eng.state().get_at_path({5});
    REQUIRE(v != nullptr);
    CHECK(v->kind == ValueKind::kBool);
    CHECK(v->b == true);
}

TEST_CASE("Engine processes set_value through task queue") {
    auto spec = make_bool_edge_spec(1, 10, "triggered");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("a", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    eng.set_value({10}, Value::Bool(false));
    REQUIRE(handlers.calls["triggered"] == 0);

    eng.set_value({10}, Value::Bool(true));
    CHECK(handlers.calls["triggered"] == 1);

    int watch_count = 0;
    auto wid = eng.watch({10}, [&](const Value*, const Value& nv) {
        watch_count++;
    });
    eng.set_value({10}, Value::Bool(false));
    CHECK(watch_count == 1);

    eng.unwatch(wid);
}

TEST_CASE("Engine processes tick through task queue") {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].fields =
        pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = 1;

    s.held_values = pb_alloc<proto_automations_HeldValueBinding>(s.held_values_count, 1);
    s.held_values[0].source_path =
        pb_alloc<uint32_t>(s.held_values[0].source_path_count, 1);
    s.held_values[0].source_path[0] = 1;
    s.held_values[0].output_path =
        pb_alloc<uint32_t>(s.held_values[0].output_path_count, 1);
    s.held_values[0].output_path[0] = 99;
    s.held_values[0].hold_ms = 100;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("hv", blob.data(), blob.size(), err) == Engine::LoadResult::kOk);

    eng.set_value({1}, Value::Bool(true));
    clk.t = 100;
    eng.tick();

    const Value* out = eng.state().get_at_path({99});
    REQUIRE(out != nullptr);
    CHECK(out->kind == ValueKind::kBool);
    CHECK(out->b == true);
}

TEST_CASE("Custom ITaskQueue receives all enqueued tasks") {
    SpyQueue spy;
    Engine eng;
    eng.set_task_queue(&spy);

    FakeClock clk;
    eng.set_clock(&clk);

    auto spec = make_bool_edge_spec(1, 1, "h");
    std::string err;
    REQUIRE(eng.load_spec("a", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    spy.recorded.clear();

    auto payload = make_bool_payload(1, true);
    eng.on_message(1, payload.data(), payload.size());
    eng.set_value({2}, Value::Int64(42));
    eng.set_values({{{3}, Value::Bool(true)}, {{4}, Value::Double(1.0)}});
    eng.tick();

    REQUIRE(spy.recorded.size() == 4);
    CHECK(std::holds_alternative<MessageTask>(spy.recorded[0]));
    CHECK(std::holds_alternative<SetValueTask>(spy.recorded[1]));
    CHECK(std::holds_alternative<SetValuesTask>(spy.recorded[2]));
    CHECK(std::holds_alternative<TickTask>(spy.recorded[3]));

    auto& msg = std::get<MessageTask>(spy.recorded[0]);
    CHECK(msg.msg_id == 1);
    CHECK(msg.payload == payload);

    auto& sv = std::get<SetValueTask>(spy.recorded[1]);
    CHECK(sv.path == std::vector<std::uint32_t>{2});
    CHECK(sv.val.i64 == 42);

    auto& svs = std::get<SetValuesTask>(spy.recorded[2]);
    CHECK(svs.assignments.size() == 2);
}

TEST_CASE("Watch callback re-entrancy defers via queue") {
    auto spec = make_set_state_spec(1, 5, 20);

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("writer", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    std::vector<int> order;

    eng.watch({20}, [&](const Value*, const Value& nv) {
        order.push_back(1);
        eng.set_value({30}, Value::Bool(true));
    });

    eng.watch({30}, [&](const Value*, const Value& nv) {
        order.push_back(2);
    });

    auto pf = make_bool_payload(5, false);
    eng.on_message(1, pf.data(), pf.size());

    auto pt = make_bool_payload(5, true);
    eng.on_message(1, pt.data(), pt.size());

    CHECK(order.size() == 2);
    CHECK(order[0] == 1);
    CHECK(order[1] == 2);

    const Value* v30 = eng.state().get_at_path({30});
    REQUIRE(v30 != nullptr);
    CHECK(v30->kind == ValueKind::kBool);
    CHECK(v30->b == true);
}

// ---------------------------------------------------------------------------
// Spy queue unit tests — task content verification
// ---------------------------------------------------------------------------

TEST_CASE("Spy queue: on_message enqueues MessageTask with correct payload") {
    SpyQueue spy;
    Engine eng;
    eng.set_task_queue(&spy);

    auto spec = make_bool_edge_spec(1, 1, "h");
    std::string err;
    FakeClock clk;
    eng.set_clock(&clk);
    eng.load_spec("a", spec.data(), spec.size(), err);

    spy.recorded.clear();
    auto payload = make_bool_payload(1, true);
    eng.on_message(1, payload.data(), payload.size());

    REQUIRE(spy.recorded.size() >= 1);
    REQUIRE(std::holds_alternative<MessageTask>(spy.recorded[0]));
    auto& msg = std::get<MessageTask>(spy.recorded[0]);
    CHECK(msg.msg_id == 1);
    CHECK(msg.payload == payload);
}

TEST_CASE("Spy queue: set_value enqueues SetValueTask") {
    SpyQueue spy;
    Engine eng;
    eng.set_task_queue(&spy);

    spy.recorded.clear();
    eng.set_value({7, 8}, Value::Double(2.5));

    REQUIRE(spy.recorded.size() >= 1);
    REQUIRE(std::holds_alternative<SetValueTask>(spy.recorded[0]));
    auto& sv = std::get<SetValueTask>(spy.recorded[0]);
    CHECK(sv.path == std::vector<std::uint32_t>{7, 8});
    CHECK(sv.val.kind == ValueKind::kDouble);
    CHECK(sv.val.d == 2.5);
}

TEST_CASE("Spy queue: set_values enqueues SetValuesTask") {
    SpyQueue spy;
    Engine eng;
    eng.set_task_queue(&spy);

    spy.recorded.clear();
    eng.set_values({{{1}, Value::Bool(true)}, {{2}, Value::Int64(10)}});

    REQUIRE(spy.recorded.size() >= 1);
    REQUIRE(std::holds_alternative<SetValuesTask>(spy.recorded[0]));
    auto& svs = std::get<SetValuesTask>(spy.recorded[0]);
    REQUIRE(svs.assignments.size() == 2);
    CHECK(svs.assignments[0].first == std::vector<std::uint32_t>{1});
    CHECK(svs.assignments[1].first == std::vector<std::uint32_t>{2});
}

TEST_CASE("Spy queue: tick enqueues TickTask") {
    SpyQueue spy;
    FakeClock clk;
    Engine eng;
    eng.set_task_queue(&spy);
    eng.set_clock(&clk);

    spy.recorded.clear();
    eng.tick();

    REQUIRE(spy.recorded.size() >= 1);
    CHECK(std::holds_alternative<TickTask>(spy.recorded[0]));
}

// ---------------------------------------------------------------------------
// Drain behavior tests
// ---------------------------------------------------------------------------

TEST_CASE("Drain re-entrancy guard: nested drain is no-op, outer drain processes all") {
    SpyQueue spy;
    Engine eng;
    eng.set_task_queue(&spy);

    int watch_fire_count = 0;
    eng.watch({50}, [&](const Value*, const Value&) {
        watch_fire_count++;
        eng.set_value({51}, Value::Bool(true));
    });

    eng.set_value({50}, Value::Bool(true));

    CHECK(watch_fire_count == 1);

    const Value* v51 = eng.state().get_at_path({51});
    REQUIRE(v51 != nullptr);
    CHECK(v51->kind == ValueKind::kBool);
    CHECK(v51->b == true);
}

TEST_CASE("Multiple tasks enqueued during drain are processed in order") {
    Engine eng;

    std::vector<int> order;

    eng.watch({60}, [&](const Value*, const Value&) {
        order.push_back(1);
        eng.set_value({61}, Value::Int64(1));
    });

    eng.watch({61}, [&](const Value*, const Value&) {
        order.push_back(2);
        eng.set_value({62}, Value::Int64(2));
    });

    eng.watch({62}, [&](const Value*, const Value&) {
        order.push_back(3);
    });

    eng.set_value({60}, Value::Bool(true));

    REQUIRE(order.size() == 3);
    CHECK(order[0] == 1);
    CHECK(order[1] == 2);
    CHECK(order[2] == 3);

    CHECK(eng.state().get_at_path({61})->i64 == 1);
    CHECK(eng.state().get_at_path({62})->i64 == 2);
}

TEST_CASE("Engine drain with empty queue is no-op") {
    Engine eng;
    const Value* v = eng.state().get_at_path({999});
    CHECK(v == nullptr);
}

// ---------------------------------------------------------------------------
// Regression tests — default queue preserves existing behavior
// ---------------------------------------------------------------------------

TEST_CASE("Default queue: on_message triggers handler") {
    auto spec = make_bool_edge_spec(1, 3, "reg_handler");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("a", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    auto pf = make_bool_payload(3, false);
    eng.on_message(1, pf.data(), pf.size());
    auto pt = make_bool_payload(3, true);
    eng.on_message(1, pt.data(), pt.size());

    CHECK(handlers.calls["reg_handler"] == 1);
}

TEST_CASE("Default queue: set_value triggers edge automation") {
    auto spec = make_bool_edge_spec(1, 4, "edge_handler");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("a", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    eng.set_value({4}, Value::Bool(false));
    eng.set_value({4}, Value::Bool(true));
    CHECK(handlers.calls["edge_handler"] == 1);
}

TEST_CASE("Default queue: set_values batch triggers single automation pass") {
    auto spec = make_bool_edge_spec(1, 6, "batch_handler");

    FakeClock clk;
    FakeHandlers handlers;
    Engine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("a", spec.data(), spec.size(), err) == Engine::LoadResult::kOk);

    eng.set_values({{{6}, Value::Bool(true)}});
    CHECK(handlers.calls["batch_handler"] == 1);
}
