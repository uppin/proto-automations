#include "proto_automations/loaded_spec.hpp"

#include "proto_automations/behavior_tree.hpp"

#include <pb_decode.h>

#include <cstring>
#include <set>
#include <vector>

namespace proto_automations {

LoadedSpec::~LoadedSpec() {
    if (spec_owns_pb_heap_)
        pb_release(proto_automations_AutomationSpec_fields, &spec);
}

LoadedSpec::LoadedSpec(LoadedSpec&& o) noexcept
    : spec(o.spec),
      table(std::move(o.table)),
      named_roots(std::move(o.named_roots)),
      spec_owns_pb_heap_(o.spec_owns_pb_heap_) {
    memset(&o.spec, 0, sizeof(o.spec));
    o.spec_owns_pb_heap_ = false;
}

LoadedSpec& LoadedSpec::operator=(LoadedSpec&& o) noexcept {
    if (this != &o) {
        if (spec_owns_pb_heap_)
            pb_release(proto_automations_AutomationSpec_fields, &spec);
        spec = o.spec;
        table = std::move(o.table);
        named_roots = std::move(o.named_roots);
        spec_owns_pb_heap_ = o.spec_owns_pb_heap_;
        memset(&o.spec, 0, sizeof(o.spec));
        o.spec_owns_pb_heap_ = false;
    }
    return *this;
}

Value value_from_scalar_pb(const proto_automations_ScalarConst& c) {
    switch (static_cast<int>(c.which_kind)) {
    case proto_automations_ScalarConst_v_bool_tag:
        return Value::Bool(c.kind.v_bool);
    case proto_automations_ScalarConst_v_int64_tag:
        return Value::Int64(c.kind.v_int64);
    case proto_automations_ScalarConst_v_uint64_tag:
        return Value::Uint64(c.kind.v_uint64);
    case proto_automations_ScalarConst_v_double_tag:
        return Value::Double(c.kind.v_double);
    case proto_automations_ScalarConst_v_string_tag:
        return Value::String(c.kind.v_string ? std::string(c.kind.v_string) : std::string());
    case proto_automations_ScalarConst_v_bytes_tag: {
        auto* b = c.kind.v_bytes;
        if (!b) return Value::Bytes({});
        return Value::Bytes(std::vector<std::uint8_t>(b->bytes, b->bytes + b->size));
    }
    case proto_automations_ScalarConst_nested_wire_tag: {
        auto* b = c.kind.nested_wire;
        if (!b) return Value::Bytes({});
        return Value::Bytes(std::vector<std::uint8_t>(b->bytes, b->bytes + b->size));
    }
    default:
        return Value::Bool(false);
    }
}

void LoadedSpec::rebuild_named_map() {
    named_roots.clear();
    for (pb_size_t i = 0; i < spec.named_exprs_count; ++i) {
        const auto& ne = spec.named_exprs[i];
        if (ne.name && ne.name[0] != '\0')
            named_roots[ne.name] = ne.root_node;
    }
}

void LoadedSpec::rebuild_decoder_table() {
    table.clear();
    for (pb_size_t mi = 0; mi < spec.messages_count; ++mi) {
        const proto_automations_MessageDescriptor& m = spec.messages[mi];
        MessageDesc md;
        md.id = m.id;
        for (pb_size_t fi = 0; fi < m.fields_count; ++fi) {
            const proto_automations_FieldDescriptor& f = m.fields[fi];
            FieldDesc fd;
            fd.tag = f.tag;
            fd.kind = static_cast<ScalarKindWire>(static_cast<int>(f.kind));
            fd.repeated = f.repeated;
            fd.nested_msg_id = f.nested_msg_id;
            md.fields.push_back(fd);
        }
        table.add_message(std::move(md));
    }
}

bool LoadedSpec::decode_from(const std::uint8_t* data, std::size_t len, std::string& err) {
    if (spec_owns_pb_heap_)
        pb_release(proto_automations_AutomationSpec_fields, &spec);
    memset(&spec, 0, sizeof(spec));
    spec_owns_pb_heap_ = false;
    pb_istream_t stream = pb_istream_from_buffer(data, len);
    if (!pb_decode(&stream, proto_automations_AutomationSpec_fields, &spec)) {
        err = stream.errmsg ? stream.errmsg : "pb_decode failed";
        return false;
    }
    spec_owns_pb_heap_ = true;
    rebuild_named_map();
    rebuild_decoder_table();
    return true;
}

bool LoadedSpec::adopt_static_tree(const proto_automations_AutomationSpec& src,
                                   std::string& err) {
    if (spec_owns_pb_heap_)
        pb_release(proto_automations_AutomationSpec_fields, &spec);
    spec = src;
    spec_owns_pb_heap_ = false;
    rebuild_named_map();
    rebuild_decoder_table();
    return validate(err);
}

static bool valid_expr_ref(pb_size_t count, std::uint32_t idx) {
    return idx < static_cast<std::uint32_t>(count);
}

bool LoadedSpec::validate(std::string& err) const {
    if (spec.messages_count == 0) {
        err = "no messages";
        return false;
    }
    std::set<std::uint32_t> msg_ids;
    for (pb_size_t i = 0; i < spec.messages_count; ++i)
        msg_ids.insert(spec.messages[i].id);
    if (!msg_ids.count(spec.root_msg_id)) {
        err = "root_msg_id not found";
        return false;
    }

    pb_size_t ec = spec.expr_nodes_count;
    for (pb_size_t i = 0; i < ec; ++i) {
        const proto_automations_ExprNode& n = spec.expr_nodes[i];
        for (pb_size_t c = 0; c < n.child_indices_count; ++c) {
            if (!valid_expr_ref(ec, n.child_indices[c])) {
                err = "expr child index out of range";
                return false;
            }
        }
        switch (n.kind) {
        case proto_automations_ExprKind_EXPR_KIND_FIELD_REF:
            if (n.field_path_count == 0) {
                err = "FIELD_REF empty path";
                return false;
            }
            break;
        case proto_automations_ExprKind_EXPR_KIND_CONST:
            if (!n.has_const_value) {
                err = "CONST missing value";
                return false;
            }
            break;
        case proto_automations_ExprKind_EXPR_KIND_CMP:
        case proto_automations_ExprKind_EXPR_KIND_ARITH:
            if (n.child_indices_count != 2) {
                err = "CMP/ARITH needs 2 children";
                return false;
            }
            break;
        case proto_automations_ExprKind_EXPR_KIND_LOGIC:
            if (n.logic_op == proto_automations_LogicOp_LOGIC_OP_NOT) {
                if (n.child_indices_count != 1) {
                    err = "NOT needs 1 child";
                    return false;
                }
            } else if (n.child_indices_count < 2) {
                err = "AND/OR needs >=2 children";
                return false;
            }
            break;
        case proto_automations_ExprKind_EXPR_KIND_EDGE:
        case proto_automations_ExprKind_EXPR_KIND_FOR_DURATION:
        case proto_automations_ExprKind_EXPR_KIND_WINDOW:
            if (n.child_indices_count != 1) {
                err = "edge/duration/window needs 1 child";
                return false;
            }
            break;
        case proto_automations_ExprKind_EXPR_KIND_NAMED_REF:
            if (!n.named_ref || n.named_ref[0] == '\0') {
                err = "empty NAMED_REF";
                return false;
            }
            if (!named_roots.count(n.named_ref)) {
                err = "unknown named expr";
                return false;
            }
            break;
        default:
            break;
        }
    }

    for (pb_size_t t = 0; t < spec.triggers_count; ++t) {
        const proto_automations_Trigger& tr = spec.triggers[t];
        if (!valid_expr_ref(ec, tr.condition_root)) {
            err = "trigger condition_root invalid";
            return false;
        }
        for (pb_size_t a = 0; a < tr.actions_count; ++a) {
            const proto_automations_Action& ac = tr.actions[a];
            if (ac.which_kind == proto_automations_Action_set_state_tag) {
                if (!valid_expr_ref(ec, ac.kind.set_state.value_expr)) {
                    err = "set_state expr invalid";
                    return false;
                }
            }
        }
    }

    for (pb_size_t i = 0; i < spec.named_exprs_count; ++i) {
        if (!valid_expr_ref(ec, spec.named_exprs[i].root_node)) {
            err = "named expr root invalid";
            return false;
        }
    }

    static constexpr pb_size_t kMaxPathDepth = 8;
    std::set<std::vector<std::uint32_t>> seen_outputs;
    for (pb_size_t i = 0; i < spec.held_values_count; ++i) {
        const auto& hv = spec.held_values[i];
        if (hv.source_path_count == 0) {
            err = "held_value empty source_path";
            return false;
        }
        if (hv.output_path_count == 0) {
            err = "held_value empty output_path";
            return false;
        }
        if (hv.source_path_count > kMaxPathDepth) {
            err = "held_value source_path exceeds max depth";
            return false;
        }
        if (hv.output_path_count > kMaxPathDepth) {
            err = "held_value output_path exceeds max depth";
            return false;
        }
        if (hv.hold_ms == 0) {
            err = "held_value hold_ms must be > 0";
            return false;
        }
        std::vector<std::uint32_t> src(hv.source_path, hv.source_path + hv.source_path_count);
        std::vector<std::uint32_t> out(hv.output_path, hv.output_path + hv.output_path_count);
        if (src == out) {
            err = "held_value source_path == output_path";
            return false;
        }
        if (!seen_outputs.insert(out).second) {
            err = "held_value duplicate output_path";
            return false;
        }
    }

    for (pb_size_t i = 0; i < spec.behavior_trees_count; ++i) {
        if (!validate_behavior_tree(spec.behavior_trees[i], static_cast<std::uint32_t>(ec),
                                    err))
            return false;
    }

    return true;
}

} // namespace proto_automations
