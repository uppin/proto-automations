#include "proto_automations/compiler/decompile.hpp"
#include "proto_automations/compiler/yaml_io.hpp"

#include "automation_spec.pb.h"
#include <pb_decode.h>

#include <cstring>
#include <set>
#include <string>

namespace proto_automations::compiler {

// ── Helpers ───────────────────────────────────────────────────────────────────

// Build a tag → field-name reverse map for decompilation.
//
// Priority (highest wins):
//   1. Root message fields from the bundle (keyed by root_msg_id)
//   2. Other declared message fields from the bundle
//   3. Stored field names in AutomationSpec.messages[].fields[].name
//   4. Global bundle reverse (for external-state / strict:false paths)
//
// This ensures that for tags declared in the spec we always get the right
// symbolic name even when google.protobuf messages have the same tag number.
static std::map<uint32_t, std::string> build_tag_map(
    const proto_automations_AutomationSpec& as,
    const DescriptorBundle& bundle)
{
    std::map<uint32_t, std::string> tag_map;

    // Priority 3: spec-stored field names (lowest in this scoped lookup)
    for (pb_size_t i = 0; i < as.messages_count; ++i) {
        for (pb_size_t j = 0; j < as.messages[i].fields_count; ++j) {
            const auto& fd = as.messages[i].fields[j];
            if (fd.name) tag_map[fd.tag] = fd.name;
        }
    }

    // Priority 2: bundle fields for all declared messages (override spec-stored)
    for (pb_size_t i = 0; i < as.messages_count; ++i) {
        uint32_t mid = as.messages[i].id;
        for (const auto& [bkey, bmi] : bundle.messages) {
            if (static_cast<uint32_t>(bmi.msg_id) == mid) {
                for (const auto& fi : bmi.fields) {
                    if (!fi.name.empty()) tag_map[fi.tag] = fi.name;
                }
                break;
            }
        }
    }

    // Priority 1: root message fields from the bundle (highest — final override)
    for (const auto& [bkey, bmi] : bundle.messages) {
        if (static_cast<uint32_t>(bmi.msg_id) == as.root_msg_id) {
            for (const auto& fi : bmi.fields) {
                if (!fi.name.empty()) tag_map[fi.tag] = fi.name;
            }
            break;
        }
    }

    // NOTE: No global-bundle fallback. Tags not in the declared or root messages
    // are emitted as numeric strings and quoted by the YAML emitter when needed.

    return tag_map;
}

// Format a path array (uint32_t tags) to dotted name string.
static std::string format_path(const uint32_t* tags, pb_size_t count,
                                const std::map<uint32_t, std::string>& tag_map) {
    if (count == 0) throw CompileError("empty field path in AutomationSpec");
    std::string result;
    for (pb_size_t i = 0; i < count; ++i) {
        if (i > 0) result += ".";
        auto it = tag_map.find(tags[i]);
        if (it != tag_map.end()) {
            result += it->second;
        } else {
            result += std::to_string(tags[i]);
        }
    }
    return result;
}

// ScalarKind → kind string
static std::string scalar_kind_to_string(proto_automations_ScalarKind kind) {
    switch (kind) {
        case proto_automations_ScalarKind_SCALAR_KIND_BOOL:    return "bool";
        case proto_automations_ScalarKind_SCALAR_KIND_INT64:   return "int64";
        case proto_automations_ScalarKind_SCALAR_KIND_UINT64:  return "uint64";
        case proto_automations_ScalarKind_SCALAR_KIND_DOUBLE:  return "double";
        case proto_automations_ScalarKind_SCALAR_KIND_STRING:  return "string";
        case proto_automations_ScalarKind_SCALAR_KIND_BYTES:   return "bytes";
        case proto_automations_ScalarKind_SCALAR_KIND_MESSAGE: return "message";
        default:                                                return "bool";
    }
}

// ScalarConst → ConstValue
static ConstValue scalar_const_to_const_value(const proto_automations_ScalarConst& sc) {
    switch (sc.which_kind) {
        case proto_automations_ScalarConst_v_bool_tag:
            return ConstValue{sc.kind.v_bool};
        case proto_automations_ScalarConst_v_int64_tag:
            return ConstValue{sc.kind.v_int64};
        case proto_automations_ScalarConst_v_uint64_tag:
            return ConstValue{sc.kind.v_uint64};
        case proto_automations_ScalarConst_v_double_tag:
            return ConstValue{sc.kind.v_double};
        case proto_automations_ScalarConst_v_string_tag: {
            std::string s = sc.kind.v_string ? sc.kind.v_string : "";
            return ConstValue{s};
        }
        default:
            return ConstValue{false};
    }
}

// ── Expression decompilation ──────────────────────────────────────────────────

static ExprSource decompile_expr(const proto_automations_AutomationSpec& as,
                                  uint32_t index,
                                  const std::map<uint32_t, std::string>& tag_map) {
    if (index >= static_cast<uint32_t>(as.expr_nodes_count)) {
        throw CompileError("expr node index " + std::to_string(index) + " out of range");
    }
    const auto& node = as.expr_nodes[index];
    ExprSource e;

    switch (node.kind) {
        case proto_automations_ExprKind_EXPR_KIND_FIELD_REF: {
            std::string path = format_path(node.field_path, node.field_path_count, tag_map);
            e.string_kind = ExprSource::StringKind::FieldRef;
            e.kind = path;
            return e;
        }

        case proto_automations_ExprKind_EXPR_KIND_CONST: {
            if (!node.has_const_value) {
                e.op = "const";
                e.kind = ConstValue{false};
            } else {
                e.op = "const";
                e.kind = scalar_const_to_const_value(node.const_value);
            }
            return e;
        }

        case proto_automations_ExprKind_EXPR_KIND_CMP: {
            if (node.child_indices_count < 2) {
                throw CompileError("CMP node requires 2 children");
            }
            static const std::map<proto_automations_CmpOp, std::string> CMP_NAMES = {
                {proto_automations_CmpOp_CMP_OP_EQ, "eq"},
                {proto_automations_CmpOp_CMP_OP_NE, "ne"},
                {proto_automations_CmpOp_CMP_OP_LT, "lt"},
                {proto_automations_CmpOp_CMP_OP_LE, "le"},
                {proto_automations_CmpOp_CMP_OP_GT, "gt"},
                {proto_automations_CmpOp_CMP_OP_GE, "ge"},
            };
            auto it = CMP_NAMES.find(node.cmp_op);
            e.op = (it != CMP_NAMES.end()) ? it->second : "eq";
            auto pair = std::make_unique<ExprPair>();
            pair->left  = std::make_unique<ExprSource>(decompile_expr(as, node.child_indices[0], tag_map));
            pair->right = std::make_unique<ExprSource>(decompile_expr(as, node.child_indices[1], tag_map));
            e.kind = std::move(pair);
            return e;
        }

        case proto_automations_ExprKind_EXPR_KIND_LOGIC: {
            if (node.logic_op == proto_automations_LogicOp_LOGIC_OP_NOT) {
                if (node.child_indices_count < 1) throw CompileError("NOT node requires 1 child");
                e.op = "not";
                e.kind = std::make_unique<ExprSource>(decompile_expr(as, node.child_indices[0], tag_map));
                return e;
            }
            e.op = (node.logic_op == proto_automations_LogicOp_LOGIC_OP_OR) ? "or" : "and";
            auto children = std::make_unique<ExprChildren>();
            for (pb_size_t i = 0; i < node.child_indices_count; ++i) {
                children->children.push_back(decompile_expr(as, node.child_indices[i], tag_map));
            }
            e.kind = std::move(children);
            return e;
        }

        case proto_automations_ExprKind_EXPR_KIND_ARITH: {
            if (node.child_indices_count < 2) throw CompileError("ARITH node requires 2 children");
            static const std::map<proto_automations_ArithOp, std::string> ARITH_NAMES = {
                {proto_automations_ArithOp_ARITH_OP_ADD, "add"},
                {proto_automations_ArithOp_ARITH_OP_SUB, "sub"},
                {proto_automations_ArithOp_ARITH_OP_MUL, "mul"},
                {proto_automations_ArithOp_ARITH_OP_DIV, "div"},
                {proto_automations_ArithOp_ARITH_OP_MOD, "mod"},
            };
            auto it = ARITH_NAMES.find(node.arith_op);
            e.op = (it != ARITH_NAMES.end()) ? it->second : "add";
            auto pair = std::make_unique<ExprPair>();
            pair->left  = std::make_unique<ExprSource>(decompile_expr(as, node.child_indices[0], tag_map));
            pair->right = std::make_unique<ExprSource>(decompile_expr(as, node.child_indices[1], tag_map));
            e.kind = std::move(pair);
            return e;
        }

        case proto_automations_ExprKind_EXPR_KIND_EDGE: {
            if (node.child_indices_count < 1) throw CompileError("EDGE node requires 1 child");
            static const std::map<proto_automations_EdgeKind, std::string> EDGE_NAMES = {
                {proto_automations_EdgeKind_EDGE_KIND_RISING,  "rising"},
                {proto_automations_EdgeKind_EDGE_KIND_FALLING, "falling"},
                {proto_automations_EdgeKind_EDGE_KIND_CHANGED, "changed"},
            };
            auto it = EDGE_NAMES.find(node.edge_kind);
            e.op = (it != EDGE_NAMES.end()) ? it->second : "rising";
            e.kind = std::make_unique<ExprSource>(decompile_expr(as, node.child_indices[0], tag_map));
            return e;
        }

        case proto_automations_ExprKind_EXPR_KIND_FOR_DURATION: {
            if (node.child_indices_count < 1) throw CompileError("FOR_DURATION node requires 1 child");
            e.op = "held";
            auto held = std::make_unique<HeldExprSource>();
            held->child  = std::make_unique<ExprSource>(decompile_expr(as, node.child_indices[0], tag_map));
            held->for_ms = node.duration_ms;
            e.kind = std::move(held);
            return e;
        }

        case proto_automations_ExprKind_EXPR_KIND_WINDOW: {
            if (node.child_indices_count < 1) throw CompileError("WINDOW node requires 1 child");
            static const std::map<proto_automations_AggrKind, std::string> AGGR_NAMES = {
                {proto_automations_AggrKind_AGGR_KIND_MIN,   "min"},
                {proto_automations_AggrKind_AGGR_KIND_MAX,   "max"},
                {proto_automations_AggrKind_AGGR_KIND_AVG,   "avg"},
                {proto_automations_AggrKind_AGGR_KIND_COUNT, "count"},
                {proto_automations_AggrKind_AGGR_KIND_SUM,   "sum"},
            };
            auto agg_it = AGGR_NAMES.find(node.aggr_kind);
            std::string agg = (agg_it != AGGR_NAMES.end()) ? agg_it->second : "avg";

            e.op = "window";
            auto win = std::make_unique<WindowExprSource>();
            win->child = std::make_unique<ExprSource>(decompile_expr(as, node.child_indices[0], tag_map));
            win->ms    = node.window_ms;
            win->agg   = agg;
            e.kind = std::move(win);
            return e;
        }

        case proto_automations_ExprKind_EXPR_KIND_NAMED_REF: {
            std::string name = node.named_ref ? node.named_ref : "";
            e.op = "ref";
            e.string_kind = ExprSource::StringKind::Ref;
            e.kind = name;
            return e;
        }

        default:
            throw CompileError("unsupported ExprKind for decompile: " + std::to_string(node.kind));
    }
}

// ── Action decompilation ──────────────────────────────────────────────────────

static ActionSource decompile_action(const proto_automations_AutomationSpec& as,
                                      const proto_automations_Action& act,
                                      const std::map<uint32_t, std::string>& tag_map,
                                      const std::map<uint32_t, std::string>& msg_id_to_name) {
    ActionSource a;

    if (act.which_kind == proto_automations_Action_call_handler_tag) {
        a.call = act.kind.call_handler.name ? act.kind.call_handler.name : "";
        for (pb_size_t i = 0; i < act.kind.call_handler.args_count; ++i) {
            a.args.push_back(scalar_const_to_const_value(act.kind.call_handler.args[i]));
        }
        return a;
    }

    if (act.which_kind == proto_automations_Action_emit_message_tag) {
        auto emit = std::make_unique<EmitSource>();
        auto it = msg_id_to_name.find(act.kind.emit_message.message_id);
        emit->message = (it != msg_id_to_name.end()) ? it->second
                                                      : std::to_string(act.kind.emit_message.message_id);
        for (pb_size_t i = 0; i < act.kind.emit_message.assigns_count; ++i) {
            const auto& fa = act.kind.emit_message.assigns[i];
            FieldAssignSource fas;
            fas.path = format_path(fa.path, fa.path_count, tag_map);
            if (fa.has_value) fas.value = scalar_const_to_const_value(fa.value);
            emit->assigns.push_back(std::move(fas));
        }
        a.emit = std::move(emit);
        return a;
    }

    if (act.which_kind == proto_automations_Action_set_state_tag) {
        auto set = std::make_unique<SetStateSource>();
        set->path  = format_path(act.kind.set_state.path, act.kind.set_state.path_count, tag_map);
        set->value = decompile_expr(as, act.kind.set_state.value_expr, tag_map);
        a.set = std::move(set);
        return a;
    }

    throw CompileError("action missing call, emit, or set");
}

// ── Public entry: decompile ───────────────────────────────────────────────────

DecompileResult decompile(const uint8_t* spec_bytes, size_t spec_len,
                           const DescriptorBundle& bundle) {
    DecompileResult result;

    proto_automations_AutomationSpec as = proto_automations_AutomationSpec_init_zero;

    // Decode protobuf bytes
    pb_istream_t stream = pb_istream_from_buffer(spec_bytes, spec_len);
    if (!pb_decode(&stream, proto_automations_AutomationSpec_fields, &as)) {
        result.error = "failed to decode AutomationSpec";
        return result;
    }

    try {
        // Build tag → field-name map (scoped to declared messages, with bundle fallback)
        auto tag_map = build_tag_map(as, bundle);

        // Build msg_id → symbolic name map
        std::map<uint32_t, std::string> msg_id_to_name;
        for (pb_size_t i = 0; i < as.messages_count; ++i) {
            uint32_t id = as.messages[i].id;
            std::string name = as.messages[i].name ? as.messages[i].name : std::to_string(id);
            if (name.empty()) name = std::to_string(id);
            msg_id_to_name[id] = name;
        }
        // Prefer the local name from the bundle if available
        for (auto& [k, v] : msg_id_to_name) {
            for (const auto& [bname, mi] : bundle.messages) {
                if (static_cast<uint32_t>(mi.msg_id) == k && !mi.local_name.empty()) {
                    v = mi.local_name;
                    break;
                }
            }
        }

        SpecSource spec;
        spec.strict = true;

        // ── Root ──────────────────────────────────────────────────────────
        auto root_it = msg_id_to_name.find(as.root_msg_id);
        spec.root = (root_it != msg_id_to_name.end()) ? root_it->second
                                                       : std::to_string(as.root_msg_id);

        // ── Messages ──────────────────────────────────────────────────────
        for (pb_size_t i = 0; i < as.messages_count; ++i) {
            const auto& md = as.messages[i];
            MessageSource m;
            auto name_it = msg_id_to_name.find(md.id);
            m.id   = (name_it != msg_id_to_name.end()) ? name_it->second : std::to_string(md.id);
            m.name = md.name ? md.name : m.id;
            for (pb_size_t j = 0; j < md.fields_count; ++j) {
                const auto& fd = md.fields[j];
                FieldSource f;
                // Use tag_map (scoped reverse) for the symbolic name
                auto tit = tag_map.find(fd.tag);
                std::string fname = (tit != tag_map.end()) ? tit->second
                                  : (fd.name ? std::string(fd.name) : std::to_string(fd.tag));
                f.tag      = fname;
                f.name     = fd.name ? fd.name : "";
                f.kind     = scalar_kind_to_string(fd.kind);
                f.repeated = fd.repeated;
                m.fields.push_back(std::move(f));
            }
            spec.messages.push_back(std::move(m));
        }

        // ── Named expressions ─────────────────────────────────────────────
        for (pb_size_t i = 0; i < as.named_exprs_count; ++i) {
            const auto& ne = as.named_exprs[i];
            if (!ne.name) continue;
            std::string name = ne.name;
            spec.named[name] = decompile_expr(as, ne.root_node, tag_map);
        }

        // ── Held values ───────────────────────────────────────────────────
        for (pb_size_t i = 0; i < as.held_values_count; ++i) {
            const auto& hv = as.held_values[i];
            HeldValueSource hvs;
            hvs.source  = format_path(hv.source_path, hv.source_path_count, tag_map);
            hvs.output  = format_path(hv.output_path, hv.output_path_count, tag_map);
            hvs.hold_ms = hv.hold_ms;
            spec.held_values.push_back(std::move(hvs));
        }

        // ── Triggers ──────────────────────────────────────────────────────
        for (pb_size_t i = 0; i < as.triggers_count; ++i) {
            const auto& tr = as.triggers[i];
            TriggerSource t;
            t.when = decompile_expr(as, tr.condition_root, tag_map);
            t.fire = (tr.fire_mode == proto_automations_FireMode_FIRE_MODE_LEVEL) ? "level" : "edge";
            t.min_interval_ms = tr.min_interval_ms;
            for (pb_size_t j = 0; j < tr.actions_count; ++j) {
                t.actions.push_back(decompile_action(as, tr.actions[j], tag_map, msg_id_to_name));
            }
            spec.triggers.push_back(std::move(t));
        }

        // ── Strict detection ──────────────────────────────────────────────
        // Build set of field tags native to the root message (from bundle + spec).
        // Any path whose first tag falls outside this set requires strict: false.
        std::set<uint32_t> root_field_tags;
        for (const auto& [bkey, bmi] : bundle.messages) {
            if (static_cast<uint32_t>(bmi.msg_id) == as.root_msg_id) {
                for (const auto& fi : bmi.fields) root_field_tags.insert(fi.tag);
                break;
            }
        }
        for (pb_size_t i = 0; i < as.messages_count; ++i) {
            if (as.messages[i].id == as.root_msg_id) {
                for (pb_size_t j = 0; j < as.messages[i].fields_count; ++j)
                    root_field_tags.insert(as.messages[i].fields[j].tag);
                break;
            }
        }
        auto outside_root = [&](const uint32_t* tags, pb_size_t count) -> bool {
            return count > 0 && root_field_tags.find(tags[0]) == root_field_tags.end();
        };

        bool need_strict_false = false;
        for (pb_size_t i = 0; i < as.expr_nodes_count && !need_strict_false; ++i) {
            const auto& en = as.expr_nodes[i];
            if (en.kind == proto_automations_ExprKind_EXPR_KIND_FIELD_REF)
                need_strict_false = outside_root(en.field_path, en.field_path_count);
        }
        for (pb_size_t i = 0; i < as.triggers_count && !need_strict_false; ++i) {
            for (pb_size_t j = 0; j < as.triggers[i].actions_count && !need_strict_false; ++j) {
                const auto& act = as.triggers[i].actions[j];
                if (act.which_kind == proto_automations_Action_set_state_tag)
                    need_strict_false = outside_root(
                        act.kind.set_state.path, act.kind.set_state.path_count);
                else if (act.which_kind == proto_automations_Action_emit_message_tag)
                    for (pb_size_t k = 0; k < act.kind.emit_message.assigns_count && !need_strict_false; ++k)
                        need_strict_false = outside_root(
                            act.kind.emit_message.assigns[k].path,
                            act.kind.emit_message.assigns[k].path_count);
            }
        }
        for (pb_size_t i = 0; i < as.held_values_count && !need_strict_false; ++i)
            need_strict_false =
                outside_root(as.held_values[i].source_path, as.held_values[i].source_path_count) ||
                outside_root(as.held_values[i].output_path, as.held_values[i].output_path_count);

        spec.strict = !need_strict_false;

        // ── Emit YAML ─────────────────────────────────────────────────────
        result.yaml = emit_yaml(spec);

    } catch (const CompileError& e) {
        result.error = e.what();
        pb_release(proto_automations_AutomationSpec_fields, &as);
        return result;
    } catch (const std::exception& e) {
        result.error = e.what();
        pb_release(proto_automations_AutomationSpec_fields, &as);
        return result;
    }

    pb_release(proto_automations_AutomationSpec_fields, &as);
    return result;
}

} // namespace proto_automations::compiler
