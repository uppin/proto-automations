#include <catch2/catch_test_macros.hpp>

#include "proto_automations/evaluator.hpp"
#include "proto_automations/loaded_spec.hpp"
#include "proto_automations/state_tree.hpp"

using namespace proto_automations;

static void minimal_message(proto_automations_AutomationSpec& s) {
    s.messages_count = 1;
    s.messages[0].id = 1;
    std::strncpy(s.messages[0].name, "Root", sizeof(s.messages[0].name));
    s.messages[0].fields_count = 1;
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_DOUBLE;
    std::strncpy(s.messages[0].fields[0].name, "x", sizeof(s.messages[0].fields[0].name));
    s.messages[0].fields[0].repeated = false;
    s.root_msg_id = 1;
}

TEST_CASE("CMP and CONST expressions") {
    LoadedSpec ls;
    minimal_message(ls.spec);

    ls.spec.expr_nodes_count = 3;
    ls.spec.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_CONST;
    ls.spec.expr_nodes[0].has_const_value = true;
    ls.spec.expr_nodes[0].const_value.which_kind = proto_automations_ScalarConst_v_double_tag;
    ls.spec.expr_nodes[0].const_value.kind.v_double = 5.0;

    ls.spec.expr_nodes[1].kind = proto_automations_ExprKind_EXPR_KIND_CONST;
    ls.spec.expr_nodes[1].has_const_value = true;
    ls.spec.expr_nodes[1].const_value.which_kind = proto_automations_ScalarConst_v_double_tag;
    ls.spec.expr_nodes[1].const_value.kind.v_double = 3.0;

    ls.spec.expr_nodes[2].kind = proto_automations_ExprKind_EXPR_KIND_CMP;
    ls.spec.expr_nodes[2].cmp_op = proto_automations_CmpOp_CMP_OP_GT;
    ls.spec.expr_nodes[2].child_indices_count = 2;
    ls.spec.expr_nodes[2].child_indices[0] = 0;
    ls.spec.expr_nodes[2].child_indices[1] = 1;

    ls.rebuild_named_map();
    ls.rebuild_decoder_table();
    std::string err;
    REQUIRE(ls.validate(err));

    ExprEvaluator ev;
    ev.reset(ls.spec.expr_nodes_count);
    StateTree st;
    REQUIRE(ev.eval_bool(ls, 2, st, 0, err));
    REQUIRE(err.empty());

    ls.spec.expr_nodes[2].cmp_op = proto_automations_CmpOp_CMP_OP_LT;
    REQUIRE_FALSE(ev.eval_bool(ls, 2, st, 0, err));
}

TEST_CASE("FIELD_REF reads state") {
    LoadedSpec ls;
    minimal_message(ls.spec);
    ls.spec.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;

    ls.spec.expr_nodes_count = 1;
    ls.spec.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    ls.spec.expr_nodes[0].field_path_count = 1;
    ls.spec.expr_nodes[0].field_path[0] = 1;

    ls.rebuild_named_map();
    ls.rebuild_decoder_table();
    std::string err;
    REQUIRE(ls.validate(err));

    StateTree st;
    st.set_at_path({1}, Value::Bool(true));

    ExprEvaluator ev;
    ev.reset(1);
    REQUIRE(ev.eval_bool(ls, 0, st, 0, err));
}
