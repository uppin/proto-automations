#include <catch2/catch_test_macros.hpp>

#include "proto_automations/multi_engine.hpp"

#include "test_helpers.hpp"

#include <cstring>

using namespace proto_automations;
using namespace proto_automations::test;

static std::vector<std::uint8_t> minimal_good_spec() {
    SpecGuard sg;
    auto& s = sg.spec;
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 7;
    s.root_msg_id = 7;
    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 1);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_CONST;
    s.expr_nodes[0].has_const_value = true;
    s.expr_nodes[0].const_value.which_kind = proto_automations_ScalarConst_v_bool_tag;
    s.expr_nodes[0].const_value.kind.v_bool = false;
    std::vector<std::uint8_t> blob;
    if (!test::encode_spec(s, blob))
        return {};
    return blob;
}

TEST_CASE("Hot reload replaces spec; failed validate keeps previous") {
    std::vector<std::uint8_t> good = minimal_good_spec();
    REQUIRE_FALSE(good.empty());

    SpecGuard sg;
    auto& bad = sg.spec;
    bad.messages = pb_alloc<proto_automations_MessageDescriptor>(bad.messages_count, 1);
    bad.messages[0].id = 1;
    bad.root_msg_id = 99;
    std::vector<std::uint8_t> badblob;
    REQUIRE(test::encode_spec(bad, badblob));

    MultiEngine eng;
    std::string err;
    REQUIRE(eng.load_spec("default", good.data(), good.size(), err) == MultiEngine::LoadResult::kOk);
    REQUIRE(eng.active_spec("default")->spec.root_msg_id == 7);

    REQUIRE(eng.load_spec("default", badblob.data(), badblob.size(), err) == MultiEngine::LoadResult::kValidateFailed);
    REQUIRE(eng.active_spec("default")->spec.root_msg_id == 7);
}
