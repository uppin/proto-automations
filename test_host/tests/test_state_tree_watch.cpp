#include <catch2/catch_test_macros.hpp>

#include "proto_automations/state_tree.hpp"

#include <vector>

using namespace proto_automations;

// ---------------------------------------------------------------------------
// Unit Tests — StateTree watch/unwatch
// ---------------------------------------------------------------------------

TEST_CASE("StateTree watch returns incrementing IDs") {
    StateTree st;

    auto id1 = st.watch({1}, [](const Value*, const Value&) {});
    auto id2 = st.watch({2}, [](const Value*, const Value&) {});
    auto id3 = st.watch({3}, [](const Value*, const Value&) {});

    CHECK(id1 < id2);
    CHECK(id2 < id3);

    st.unwatch(id1);
    st.unwatch(id2);
    st.unwatch(id3);
}

TEST_CASE("StateTree watch fires with correct old/new on set_at_path") {
    StateTree st;

    bool had_old = false;
    Value cb_old;
    Value cb_new;
    int fires = 0;

    auto wid = st.watch({5}, [&](const Value* old_v, const Value& new_v) {
        had_old = (old_v != nullptr);
        if (old_v) cb_old = *old_v;
        cb_new = new_v;
        fires++;
    });

    st.set_at_path({5}, Value::Int64(10));
    REQUIRE(fires == 1);
    CHECK_FALSE(had_old);
    CHECK(cb_new.kind == ValueKind::kInt64);
    CHECK(cb_new.i64 == 10);

    st.set_at_path({5}, Value::Int64(20));
    REQUIRE(fires == 2);
    CHECK(had_old);
    CHECK(cb_old.kind == ValueKind::kInt64);
    CHECK(cb_old.i64 == 10);
    CHECK(cb_new.i64 == 20);

    st.unwatch(wid);
}

TEST_CASE("StateTree watch fires on merge_message for matching field") {
    StateTree st;

    int fires = 0;
    Value cb_new;

    auto wid = st.watch({3}, [&](const Value* /*old_v*/, const Value& new_v) {
        cb_new = new_v;
        fires++;
    });

    Value msg = Value::Message({{3, Value::Bool(true)}, {4, Value::Bool(false)}});
    st.merge_message(std::move(msg));

    CHECK(fires == 1);
    CHECK(cb_new.kind == ValueKind::kBool);
    CHECK(cb_new.b == true);

    st.unwatch(wid);
}

TEST_CASE("StateTree watch on path A does not fire when path B changes") {
    StateTree st;

    int fires = 0;
    auto wid = st.watch({10}, [&](const Value*, const Value&) { fires++; });

    st.set_at_path({20}, Value::Bool(true));
    CHECK(fires == 0);

    st.set_at_path({10}, Value::Bool(true));
    CHECK(fires == 1);

    st.unwatch(wid);
}

TEST_CASE("StateTree multiple watches on same path both fire") {
    StateTree st;

    int count_a = 0;
    int count_b = 0;

    auto wa = st.watch({7}, [&](const Value*, const Value&) { count_a++; });
    auto wb = st.watch({7}, [&](const Value*, const Value&) { count_b++; });

    st.set_at_path({7}, Value::Double(1.0));

    CHECK(count_a == 1);
    CHECK(count_b == 1);

    st.unwatch(wa);
    st.unwatch(wb);
}

TEST_CASE("StateTree unwatch returns true for valid ID, false for invalid") {
    StateTree st;

    auto wid = st.watch({1}, [](const Value*, const Value&) {});
    CHECK(st.unwatch(wid) == true);
    CHECK(st.unwatch(wid) == false);
    CHECK(st.unwatch(9999) == false);
}

TEST_CASE("StateTree after unwatch callback is not called") {
    StateTree st;

    int fires = 0;
    auto wid = st.watch({1}, [&](const Value*, const Value&) { fires++; });

    st.set_at_path({1}, Value::Bool(true));
    REQUIRE(fires == 1);

    st.unwatch(wid);

    st.set_at_path({1}, Value::Bool(false));
    CHECK(fires == 1);
}

TEST_CASE("StateTree watch fires on replace_root_message with empty path") {
    StateTree st;

    int fires = 0;
    auto wid = st.watch({}, [&](const Value*, const Value& new_v) {
        fires++;
        CHECK(new_v.kind == ValueKind::kMessage);
    });

    Value msg = Value::Message({{1, Value::Bool(true)}});
    st.replace_root_message(std::move(msg));

    CHECK(fires == 1);

    st.unwatch(wid);
}

TEST_CASE("StateTree unwatch during callback is safe") {
    StateTree st;

    StateTree::WatchId wid = 0;
    int fires = 0;

    wid = st.watch({1}, [&](const Value*, const Value&) {
        fires++;
        st.unwatch(wid);
    });

    st.set_at_path({1}, Value::Bool(true));
    CHECK(fires == 1);

    st.set_at_path({1}, Value::Bool(false));
    CHECK(fires == 1);
}
