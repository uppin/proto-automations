#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "proto_automations/evaluator.hpp"
#include "proto_automations/loaded_spec.hpp"
#include "proto_automations/state_tree.hpp"

using namespace proto_automations;

static void bool_field_spec(proto_automations_AutomationSpec& s) {
    s.messages_count = 1;
    s.messages[0].id = 1;
    s.messages[0].fields_count = 1;
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = 1;
}

TEST_CASE("EDGE RISING detects false to true") {
    LoadedSpec ls;
    bool_field_spec(ls.spec);

    // 0: FIELD_REF path [1]
    // 1: EDGE RISING child 0
    ls.spec.expr_nodes_count = 2;
    ls.spec.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    ls.spec.expr_nodes[0].field_path_count = 1;
    ls.spec.expr_nodes[0].field_path[0] = 1;

    ls.spec.expr_nodes[1].kind = proto_automations_ExprKind_EXPR_KIND_EDGE;
    ls.spec.expr_nodes[1].edge_kind = proto_automations_EdgeKind_EDGE_KIND_RISING;
    ls.spec.expr_nodes[1].child_indices_count = 1;
    ls.spec.expr_nodes[1].child_indices[0] = 0;

    ls.rebuild_named_map();
    ls.rebuild_decoder_table();
    std::string err;
    REQUIRE(ls.validate(err));

    StateTree st;
    st.set_at_path({1}, Value::Bool(false));

    ExprEvaluator ev;
    ev.reset(2);
    REQUIRE_FALSE(ev.eval_bool(ls, 1, st, 0, err));
    st.set_at_path({1}, Value::Bool(true));
    REQUIRE(ev.eval_bool(ls, 1, st, 100, err));
}

TEST_CASE("FOR_DURATION requires sustained true") {
    LoadedSpec ls;
    bool_field_spec(ls.spec);

    ls.spec.expr_nodes_count = 2;
    ls.spec.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    ls.spec.expr_nodes[0].field_path_count = 1;
    ls.spec.expr_nodes[0].field_path[0] = 1;

    ls.spec.expr_nodes[1].kind = proto_automations_ExprKind_EXPR_KIND_FOR_DURATION;
    ls.spec.expr_nodes[1].duration_ms = 50;
    ls.spec.expr_nodes[1].child_indices_count = 1;
    ls.spec.expr_nodes[1].child_indices[0] = 0;

    ls.rebuild_named_map();
    ls.rebuild_decoder_table();
    std::string err;
    REQUIRE(ls.validate(err));

    StateTree st;
    st.set_at_path({1}, Value::Bool(true));

    ExprEvaluator ev;
    ev.reset(2);
    REQUIRE_FALSE(ev.eval_bool(ls, 1, st, 0, err));
    REQUIRE_FALSE(ev.eval_bool(ls, 1, st, 40, err));
    REQUIRE(ev.eval_bool(ls, 1, st, 55, err));
}

TEST_CASE("WINDOW AVG sliding") {
    LoadedSpec ls;
    bool_field_spec(ls.spec);

    ls.spec.expr_nodes_count = 2;
    ls.spec.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    ls.spec.expr_nodes[0].field_path_count = 1;
    ls.spec.expr_nodes[0].field_path[0] = 1;
    ls.spec.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_DOUBLE;

    ls.spec.expr_nodes[1].kind = proto_automations_ExprKind_EXPR_KIND_WINDOW;
    ls.spec.expr_nodes[1].window_ms = 100;
    ls.spec.expr_nodes[1].aggr_kind = proto_automations_AggrKind_AGGR_KIND_AVG;
    ls.spec.expr_nodes[1].child_indices_count = 1;
    ls.spec.expr_nodes[1].child_indices[0] = 0;

    ls.rebuild_named_map();
    ls.rebuild_decoder_table();
    std::string err;
    REQUIRE(ls.validate(err));

    StateTree st;
    ExprEvaluator ev;
    ev.reset(2);

    st.set_at_path({1}, Value::Double(10));
    Value out;
    REQUIRE(ev.eval_as_value(ls, 1, st, 0, out, err));
    REQUIRE(out.kind == ValueKind::kDouble);
    REQUIRE(out.d == Catch::Approx(10));

    st.set_at_path({1}, Value::Double(20));
    REQUIRE(ev.eval_as_value(ls, 1, st, 50, out, err));
    REQUIRE(out.d == Catch::Approx(15));

    REQUIRE(ev.eval_as_value(ls, 1, st, 105, out, err));
    REQUIRE(out.d == Catch::Approx(20));
}
