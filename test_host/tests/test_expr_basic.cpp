#include <catch2/catch_test_macros.hpp>

#include "proto_automations/evaluator.hpp"
#include "proto_automations/loaded_spec.hpp"
#include "proto_automations/state_tree.hpp"

#include "test_helpers.hpp"

using namespace proto_automations;
using namespace proto_automations::test;

static void minimal_message(proto_automations_AutomationSpec& s) {
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].name = strdup("Root");
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_DOUBLE;
    s.messages[0].fields[0].name = strdup("x");
    s.messages[0].fields[0].repeated = false;
    s.root_msg_id = 1;
}

TEST_CASE("CMP and CONST expressions") {
    LoadedSpec ls;
    minimal_message(ls.spec);

    ls.spec.expr_nodes = pb_alloc<proto_automations_ExprNode>(ls.spec.expr_nodes_count, 3);
    auto* en = ls.spec.expr_nodes;
    en[0].kind = proto_automations_ExprKind_EXPR_KIND_CONST;
    en[0].has_const_value = true;
    en[0].const_value.which_kind = proto_automations_ScalarConst_v_double_tag;
    en[0].const_value.kind.v_double = 5.0;

    en[1].kind = proto_automations_ExprKind_EXPR_KIND_CONST;
    en[1].has_const_value = true;
    en[1].const_value.which_kind = proto_automations_ScalarConst_v_double_tag;
    en[1].const_value.kind.v_double = 3.0;

    en[2].kind = proto_automations_ExprKind_EXPR_KIND_CMP;
    en[2].cmp_op = proto_automations_CmpOp_CMP_OP_GT;
    en[2].child_indices = pb_alloc<uint32_t>(en[2].child_indices_count, 2);
    en[2].child_indices[0] = 0;
    en[2].child_indices[1] = 1;
    ls.spec_owns_pb_heap_ = true;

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

    ls.spec.expr_nodes = pb_alloc<proto_automations_ExprNode>(ls.spec.expr_nodes_count, 1);
    auto* en = ls.spec.expr_nodes;
    en[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    en[0].field_path = pb_alloc<uint32_t>(en[0].field_path_count, 1);
    en[0].field_path[0] = 1;
    ls.spec_owns_pb_heap_ = true;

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
