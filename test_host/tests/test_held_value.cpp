#include <catch2/catch_test_macros.hpp>

#include "proto_automations/engine.hpp"
#include "proto_automations/held_value.hpp"

#include "test_helpers.hpp"

#include <cstring>
#include <memory>
#include <vector>

using namespace proto_automations;
using namespace proto_automations::test;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static std::vector<std::uint8_t> make_held_value_spec(std::uint32_t msg_id,
                                                       std::uint32_t source_tag,
                                                       std::uint32_t output_tag,
                                                       std::uint64_t hold_ms) {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = msg_id;
    s.messages[0].fields =
        pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = source_tag;
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = msg_id;

    s.held_values =
        pb_alloc<proto_automations_HeldValueBinding>(s.held_values_count, 1);
    s.held_values[0].source_path =
        pb_alloc<uint32_t>(s.held_values[0].source_path_count, 1);
    s.held_values[0].source_path[0] = source_tag;
    s.held_values[0].output_path =
        pb_alloc<uint32_t>(s.held_values[0].output_path_count, 1);
    s.held_values[0].output_path[0] = output_tag;
    s.held_values[0].hold_ms = hold_ms;

    std::vector<std::uint8_t> blob;
    encode_spec(s, blob);
    return blob;
}

static std::vector<std::uint8_t> make_no_held_spec(std::uint32_t msg_id) {
    SpecGuard sg;
    auto& s = sg.spec;
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = msg_id;
    s.root_msg_id = msg_id;

    std::vector<std::uint8_t> blob;
    encode_spec(s, blob);
    return blob;
}

// ---------------------------------------------------------------------------
// Acceptance Tests — Engine Integration
// ---------------------------------------------------------------------------

TEST_CASE("HeldValue: source held long enough asserts output via engine") {
    auto spec = make_held_value_spec(1, 10, 20, 1000);

    FakeClock clk;
    Engine eng;
    eng.set_clock(&clk);

    std::string err;
    REQUIRE(eng.load_spec("test", spec.data(), spec.size(), err) ==
            Engine::LoadResult::kOk);

    clk.t = 0;
    eng.set_value({10}, Value::Bool(true));

    clk.t = 999;
    eng.tick();
    const Value* out = eng.state().get_at_path({20});
    if (out) CHECK(out->as_bool() == false);

    clk.t = 1000;
    eng.tick();
    out = eng.state().get_at_path({20});
    REQUIRE(out != nullptr);
    CHECK(out->kind == ValueKind::kBool);
    CHECK(out->b == true);
}

TEST_CASE("HeldValue: release after assert deasserts immediately") {
    auto spec = make_held_value_spec(1, 10, 20, 1000);

    FakeClock clk;
    Engine eng;
    eng.set_clock(&clk);

    std::string err;
    REQUIRE(eng.load_spec("test", spec.data(), spec.size(), err) ==
            Engine::LoadResult::kOk);

    clk.t = 0;
    eng.set_value({10}, Value::Bool(true));
    clk.t = 1200;
    eng.tick();

    const Value* out = eng.state().get_at_path({20});
    REQUIRE(out != nullptr);
    REQUIRE(out->b == true);

    eng.set_value({10}, Value::Bool(false));

    out = eng.state().get_at_path({20});
    REQUIRE(out != nullptr);
    CHECK(out->b == false);
}

TEST_CASE("HeldValue: short press never asserts output") {
    auto spec = make_held_value_spec(1, 10, 20, 1000);

    FakeClock clk;
    Engine eng;
    eng.set_clock(&clk);

    std::string err;
    REQUIRE(eng.load_spec("test", spec.data(), spec.size(), err) ==
            Engine::LoadResult::kOk);

    clk.t = 0;
    eng.set_value({10}, Value::Bool(true));
    clk.t = 500;
    eng.tick();
    eng.set_value({10}, Value::Bool(false));

    const Value* out = eng.state().get_at_path({20});
    if (out) CHECK(out->as_bool() == false);
}

TEST_CASE("HeldValue: change-driven source notification without tick") {
    auto spec = make_held_value_spec(1, 10, 20, 50);

    FakeClock clk;
    Engine eng;
    eng.set_clock(&clk);

    std::string err;
    REQUIRE(eng.load_spec("test", spec.data(), spec.size(), err) ==
            Engine::LoadResult::kOk);

    clk.t = 0;
    eng.set_value({10}, Value::Bool(true));

    clk.t = 50;
    eng.set_value({10}, Value::Bool(true));

    const Value* out = eng.state().get_at_path({20});
    REQUIRE(out != nullptr);
    CHECK(out->b == true);
}

TEST_CASE("HeldValue: external set_value rejected on derived output path") {
    auto spec = make_held_value_spec(1, 10, 20, 1000);

    FakeClock clk;
    Engine eng;
    eng.set_clock(&clk);

    std::string err;
    REQUIRE(eng.load_spec("test", spec.data(), spec.size(), err) ==
            Engine::LoadResult::kOk);

    eng.set_value({20}, Value::Bool(true));

    const Value* out = eng.state().get_at_path({20});
    if (out) CHECK(out->as_bool() == false);
}

TEST_CASE("HeldValue: batch set_values skips derived output paths") {
    auto spec = make_held_value_spec(1, 10, 20, 1000);

    FakeClock clk;
    Engine eng;
    eng.set_clock(&clk);

    std::string err;
    REQUIRE(eng.load_spec("test", spec.data(), spec.size(), err) ==
            Engine::LoadResult::kOk);

    eng.set_values({
        {{5}, Value::Bool(true)},
        {{20}, Value::Bool(true)},
    });

    const Value* regular = eng.state().get_at_path({5});
    REQUIRE(regular != nullptr);
    CHECK(regular->b == true);

    const Value* derived = eng.state().get_at_path({20});
    if (derived) CHECK(derived->as_bool() == false);
}

TEST_CASE("HeldValue: hot reload replaces held value bindings") {
    auto spec_with = make_held_value_spec(1, 10, 20, 1000);
    auto spec_without = make_no_held_spec(1);

    FakeClock clk;
    Engine eng;
    eng.set_clock(&clk);

    std::string err;
    REQUIRE(eng.load_spec("test", spec_with.data(), spec_with.size(), err) ==
            Engine::LoadResult::kOk);

    clk.t = 0;
    eng.set_value({10}, Value::Bool(true));
    clk.t = 1500;
    eng.tick();

    const Value* out = eng.state().get_at_path({20});
    REQUIRE(out != nullptr);
    REQUIRE(out->b == true);

    REQUIRE(eng.load_spec("test", spec_without.data(), spec_without.size(), err) ==
            Engine::LoadResult::kOk);

    eng.set_value({20}, Value::Bool(false));
    out = eng.state().get_at_path({20});
    REQUIRE(out != nullptr);
    CHECK(out->b == false);
}

TEST_CASE("HeldValue: paused spec stops held value processing") {
    auto spec = make_held_value_spec(1, 10, 20, 1000);

    FakeClock clk;
    Engine eng;
    eng.set_clock(&clk);

    std::string err;
    REQUIRE(eng.load_spec("test", spec.data(), spec.size(), err) ==
            Engine::LoadResult::kOk);

    REQUIRE(eng.pause("test"));

    clk.t = 0;
    eng.set_value({10}, Value::Bool(true));
    clk.t = 2000;
    eng.tick();

    const Value* out = eng.state().get_at_path({20});
    if (out) CHECK(out->as_bool() == false);

    REQUIRE(eng.resume("test"));
    eng.tick();

    out = eng.state().get_at_path({20});
    if (out) CHECK(out->as_bool() == false);

    clk.t = 3000;
    eng.tick();

    out = eng.state().get_at_path({20});
    REQUIRE(out != nullptr);
    CHECK(out->b == true);
}

// ---------------------------------------------------------------------------
// Unit Tests — HeldValueRunner
// ---------------------------------------------------------------------------

TEST_CASE("HeldValueRunner: short press never asserts output") {
    StateTree tree;
    FakeClock clk;
    HeldValueRunner runner(tree, clk, {10}, {20}, 1000);

    clk.t = 0;
    tree.set_at_path({10}, Value::Bool(true));
    runner.on_source_changed();

    clk.t = 500;
    runner.tick(clk.t);

    tree.set_at_path({10}, Value::Bool(false));
    runner.on_source_changed();

    CHECK(runner.output() == false);
    const Value* out = tree.get_at_path({20});
    if (out) CHECK(out->as_bool() == false);
}

TEST_CASE("HeldValueRunner: hold long enough asserts output") {
    StateTree tree;
    FakeClock clk;
    HeldValueRunner runner(tree, clk, {10}, {20}, 1000);

    clk.t = 0;
    tree.set_at_path({10}, Value::Bool(true));
    runner.on_source_changed();

    clk.t = 1000;
    runner.tick(clk.t);

    CHECK(runner.output() == true);
    const Value* out = tree.get_at_path({20});
    REQUIRE(out != nullptr);
    CHECK(out->kind == ValueKind::kBool);
    CHECK(out->b == true);
}

TEST_CASE("HeldValueRunner: release before hold clears without assert") {
    StateTree tree;
    FakeClock clk;
    HeldValueRunner runner(tree, clk, {10}, {20}, 1000);

    clk.t = 0;
    tree.set_at_path({10}, Value::Bool(true));
    runner.on_source_changed();

    clk.t = 400;
    tree.set_at_path({10}, Value::Bool(false));
    runner.on_source_changed();

    CHECK(runner.output() == false);
}

TEST_CASE("HeldValueRunner: release after assert deasserts immediately") {
    StateTree tree;
    FakeClock clk;
    HeldValueRunner runner(tree, clk, {10}, {20}, 1000);

    clk.t = 0;
    tree.set_at_path({10}, Value::Bool(true));
    runner.on_source_changed();
    clk.t = 1200;
    runner.tick(clk.t);
    REQUIRE(runner.output() == true);

    tree.set_at_path({10}, Value::Bool(false));
    runner.on_source_changed();

    CHECK(runner.output() == false);
    const Value* out = tree.get_at_path({20});
    REQUIRE(out != nullptr);
    CHECK(out->b == false);
}

TEST_CASE("HeldValueRunner: source change notifies without tick") {
    StateTree tree;
    FakeClock clk;
    HeldValueRunner runner(tree, clk, {10}, {20}, 50);

    clk.t = 0;
    tree.set_at_path({10}, Value::Bool(true));
    runner.on_source_changed();
    CHECK(runner.output() == false);

    clk.t = 50;
    tree.set_at_path({10}, Value::Bool(true));
    runner.on_source_changed();

    CHECK(runner.output() == true);
}

TEST_CASE("HeldValueRunner: idempotent output writes") {
    StateTree tree;
    FakeClock clk;
    HeldValueRunner runner(tree, clk, {10}, {20}, 100);

    int write_count = 0;
    tree.watch({20}, [&](const Value*, const Value&) { write_count++; });

    clk.t = 0;
    tree.set_at_path({10}, Value::Bool(true));
    runner.on_source_changed();
    clk.t = 100;
    runner.tick(clk.t);
    REQUIRE(runner.output() == true);
    REQUIRE(write_count == 1);

    clk.t = 200;
    runner.tick(clk.t);
    CHECK(write_count == 1);

    tree.set_at_path({10}, Value::Bool(true));
    runner.on_source_changed();
    CHECK(write_count == 1);
}

TEST_CASE("HeldValueRunner implements DerivedValue interface") {
    StateTree tree;
    FakeClock clk;

    auto runner = std::make_unique<HeldValueRunner>(
        tree, clk, std::vector<std::uint32_t>{10}, std::vector<std::uint32_t>{20}, 1000u);
    DerivedValue* dv = runner.get();

    REQUIRE(dv->source_paths().size() == 1);
    CHECK(dv->source_paths()[0] == std::vector<std::uint32_t>{10});
    CHECK(dv->output_path() == std::vector<std::uint32_t>{20});
}

// ---------------------------------------------------------------------------
// Unit Tests — Validation
// ---------------------------------------------------------------------------

TEST_CASE("Validation: rejects held_value with empty source path") {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.root_msg_id = 1;

    s.held_values =
        pb_alloc<proto_automations_HeldValueBinding>(s.held_values_count, 1);
    s.held_values[0].output_path =
        pb_alloc<uint32_t>(s.held_values[0].output_path_count, 1);
    s.held_values[0].output_path[0] = 20;
    s.held_values[0].hold_ms = 1000;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    LoadedSpec ls;
    std::string err;
    REQUIRE(ls.decode_from(blob.data(), blob.size(), err));
    CHECK_FALSE(ls.validate(err));
}

TEST_CASE("Validation: rejects held_value with empty output path") {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.root_msg_id = 1;

    s.held_values =
        pb_alloc<proto_automations_HeldValueBinding>(s.held_values_count, 1);
    s.held_values[0].source_path =
        pb_alloc<uint32_t>(s.held_values[0].source_path_count, 1);
    s.held_values[0].source_path[0] = 10;
    s.held_values[0].hold_ms = 1000;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    LoadedSpec ls;
    std::string err;
    REQUIRE(ls.decode_from(blob.data(), blob.size(), err));
    CHECK_FALSE(ls.validate(err));
}

TEST_CASE("Validation: rejects held_value with hold_ms == 0") {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.root_msg_id = 1;

    s.held_values =
        pb_alloc<proto_automations_HeldValueBinding>(s.held_values_count, 1);
    s.held_values[0].source_path =
        pb_alloc<uint32_t>(s.held_values[0].source_path_count, 1);
    s.held_values[0].source_path[0] = 10;
    s.held_values[0].output_path =
        pb_alloc<uint32_t>(s.held_values[0].output_path_count, 1);
    s.held_values[0].output_path[0] = 20;
    s.held_values[0].hold_ms = 0;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    LoadedSpec ls;
    std::string err;
    REQUIRE(ls.decode_from(blob.data(), blob.size(), err));
    CHECK_FALSE(ls.validate(err));
}

TEST_CASE("Validation: rejects held_value with source == output") {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.root_msg_id = 1;

    s.held_values =
        pb_alloc<proto_automations_HeldValueBinding>(s.held_values_count, 1);
    s.held_values[0].source_path =
        pb_alloc<uint32_t>(s.held_values[0].source_path_count, 1);
    s.held_values[0].source_path[0] = 10;
    s.held_values[0].output_path =
        pb_alloc<uint32_t>(s.held_values[0].output_path_count, 1);
    s.held_values[0].output_path[0] = 10;
    s.held_values[0].hold_ms = 1000;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    LoadedSpec ls;
    std::string err;
    REQUIRE(ls.decode_from(blob.data(), blob.size(), err));
    CHECK_FALSE(ls.validate(err));
}

TEST_CASE("Validation: rejects duplicate output paths across bindings") {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.root_msg_id = 1;

    s.held_values =
        pb_alloc<proto_automations_HeldValueBinding>(s.held_values_count, 2);

    s.held_values[0].source_path =
        pb_alloc<uint32_t>(s.held_values[0].source_path_count, 1);
    s.held_values[0].source_path[0] = 10;
    s.held_values[0].output_path =
        pb_alloc<uint32_t>(s.held_values[0].output_path_count, 1);
    s.held_values[0].output_path[0] = 20;
    s.held_values[0].hold_ms = 1000;

    s.held_values[1].source_path =
        pb_alloc<uint32_t>(s.held_values[1].source_path_count, 1);
    s.held_values[1].source_path[0] = 11;
    s.held_values[1].output_path =
        pb_alloc<uint32_t>(s.held_values[1].output_path_count, 1);
    s.held_values[1].output_path[0] = 20;
    s.held_values[1].hold_ms = 1000;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    LoadedSpec ls;
    std::string err;
    REQUIRE(ls.decode_from(blob.data(), blob.size(), err));
    CHECK_FALSE(ls.validate(err));
}

TEST_CASE("Validation: rejects held_value with path depth exceeding max") {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.root_msg_id = 1;

    s.held_values =
        pb_alloc<proto_automations_HeldValueBinding>(s.held_values_count, 1);
    s.held_values[0].source_path =
        pb_alloc<uint32_t>(s.held_values[0].source_path_count, 9);
    for (int i = 0; i < 9; ++i)
        s.held_values[0].source_path[i] = static_cast<uint32_t>(i + 1);
    s.held_values[0].output_path =
        pb_alloc<uint32_t>(s.held_values[0].output_path_count, 1);
    s.held_values[0].output_path[0] = 20;
    s.held_values[0].hold_ms = 1000;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    LoadedSpec ls;
    std::string err;
    REQUIRE(ls.decode_from(blob.data(), blob.size(), err));
    CHECK_FALSE(ls.validate(err));
}

TEST_CASE("Validation: accepts valid held_value binding") {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.root_msg_id = 1;

    s.held_values =
        pb_alloc<proto_automations_HeldValueBinding>(s.held_values_count, 1);
    s.held_values[0].source_path =
        pb_alloc<uint32_t>(s.held_values[0].source_path_count, 1);
    s.held_values[0].source_path[0] = 10;
    s.held_values[0].output_path =
        pb_alloc<uint32_t>(s.held_values[0].output_path_count, 1);
    s.held_values[0].output_path[0] = 20;
    s.held_values[0].hold_ms = 1000;

    std::vector<std::uint8_t> blob;
    REQUIRE(encode_spec(s, blob));

    LoadedSpec ls;
    std::string err;
    REQUIRE(ls.decode_from(blob.data(), blob.size(), err));
    CHECK(ls.validate(err));
}
