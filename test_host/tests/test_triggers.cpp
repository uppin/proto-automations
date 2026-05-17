#include <catch2/catch_test_macros.hpp>

#include "proto_automations/multi_engine.hpp"

#include "test_helpers.hpp"

#include <cstring>

using namespace proto_automations;
using namespace proto_automations::test;

TEST_CASE("Trigger EDGE fires on condition rising edge") {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = 1;

    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 1);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = 1;

    s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
    s.triggers[0].condition_root = 0;
    s.triggers[0].fire_mode = proto_automations_FireMode_FIRE_MODE_EDGE;
    s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
    s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
    s.triggers[0].actions[0].kind.call_handler.name = strdup("hop");

    std::vector<std::uint8_t> blob;
    REQUIRE(test::encode_spec(s, blob));

    FakeClock clk;
    FakeHandlers handlers;
    MultiEngine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);

    std::string err;
    REQUIRE(eng.load_spec("default", blob.data(), blob.size(), err) == MultiEngine::LoadResult::kOk);

    std::vector<std::uint8_t> pfalse;
    test::append_tag(pfalse, 1, 0);
    test::append_varint(pfalse, 0);
    eng.on_message(1, pfalse.data(), pfalse.size());
    REQUIRE(handlers.calls["hop"] == 0);

    std::vector<std::uint8_t> ptrue;
    test::append_tag(ptrue, 1, 0);
    test::append_varint(ptrue, 1);
    eng.on_message(1, ptrue.data(), ptrue.size());
    REQUIRE(handlers.calls["hop"] == 1);

    eng.on_message(1, ptrue.data(), ptrue.size());
    REQUIRE(handlers.calls["hop"] == 1);
}

TEST_CASE("min_interval_ms rate limits LEVEL trigger") {
    SpecGuard sg;
    auto& s = sg.spec;

    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = 1;

    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 1);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_CONST;
    s.expr_nodes[0].has_const_value = true;
    s.expr_nodes[0].const_value.which_kind = proto_automations_ScalarConst_v_bool_tag;
    s.expr_nodes[0].const_value.kind.v_bool = true;

    s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
    s.triggers[0].condition_root = 0;
    s.triggers[0].fire_mode = proto_automations_FireMode_FIRE_MODE_LEVEL;
    s.triggers[0].min_interval_ms = 100;
    s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
    s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
    s.triggers[0].actions[0].kind.call_handler.name = strdup("tick");

    std::vector<std::uint8_t> blob;
    REQUIRE(test::encode_spec(s, blob));

    FakeClock clk;
    FakeHandlers handlers;
    MultiEngine eng;
    eng.set_clock(&clk);
    eng.set_handlers(&handlers);
    std::string err;
    REQUIRE(eng.load_spec("default", blob.data(), blob.size(), err) == MultiEngine::LoadResult::kOk);

    eng.tick();
    REQUIRE(handlers.calls["tick"] == 1);
    clk.t = 50;
    eng.tick();
    REQUIRE(handlers.calls["tick"] == 1);
    clk.t = 150;
    eng.tick();
    REQUIRE(handlers.calls["tick"] == 2);
}
