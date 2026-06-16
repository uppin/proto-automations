#include "proto_automations/compiler/compile.hpp"

#include "automation_spec.pb.h"
#include <pb_encode.h>

#include <algorithm>
#include <cstring>
#include <set>

namespace proto_automations::compiler {

// ── Constants ─────────────────────────────────────────────────────────────────

static constexpr uint32_t RESERVED_METRICS_ROOT = 0xFFFE;
static constexpr size_t   MAX_HELD_PATH_DEPTH   = 8;

// ── nanopb-backed builder context ────────────────────────────────────────────

struct CompileCtx {
    const DescriptorBundle& bundle;
    bool strict      = true;
    uint32_t root_msg_id = 0;

    // field_table: msg_id → set of valid root-level tags (for strict-mode check)
    std::map<uint32_t, std::set<uint32_t>> field_table;

    // Expr DAG (in-order)
    std::vector<proto_automations_ExprNode> expr_nodes;
    std::vector<proto_automations_NamedExpr> named_exprs;

    // Named expression tracking — pointer to spec.named (not copied)
    const std::map<std::string, ExprSource>* named_sources = nullptr;
    std::map<std::string, uint32_t>   named_compiled; // name → root node index
    std::set<std::string>             named_in_progress;

    ~CompileCtx() {
        // Release all heap-allocated nanopb pointers
        for (auto& en : expr_nodes) {
            pb_free(en.field_path);
            pb_free(en.child_indices);
            pb_free(en.named_ref);
            if (en.kind == proto_automations_ExprKind_EXPR_KIND_CONST && en.has_const_value) {
                if (en.const_value.which_kind == proto_automations_ScalarConst_v_string_tag)
                    pb_free(en.const_value.kind.v_string);
                if (en.const_value.which_kind == proto_automations_ScalarConst_v_bytes_tag)
                    pb_free(en.const_value.kind.v_bytes);
            }
        }
        for (auto& ne : named_exprs) {
            pb_free(ne.name);
        }
    }
};

// ── Forward declarations ──────────────────────────────────────────────────────
static uint32_t compile_expr(const ExprSource& src, CompileCtx& ctx);
static void     ensure_named_compiled(const std::string& name, CompileCtx& ctx);

// ── Path resolution ───────────────────────────────────────────────────────────

static std::vector<uint32_t> resolve_path(const std::string& raw, CompileCtx& ctx) {
    if (raw.empty()) throw CompileError("path must not be empty");

    std::vector<uint32_t> result;
    // Split by '.'
    std::string seg;
    for (size_t i = 0; i <= raw.size(); ++i) {
        char c = (i < raw.size()) ? raw[i] : '.';
        if (c == '.') {
            if (seg.empty()) throw CompileError("empty path segment in '" + raw + "'");
            // Check if numeric
            bool all_digits = !seg.empty() && std::all_of(seg.begin(), seg.end(), ::isdigit);
            uint32_t tag = 0;
            if (all_digits) {
                tag = static_cast<uint32_t>(std::stoul(seg));
            } else {
                // Look up in bundle global_field_tags
                auto it = ctx.bundle.global_field_tags.find(seg);
                if (it != ctx.bundle.global_field_tags.end()) {
                    tag = it->second;
                } else if (!ctx.strict) {
                    throw CompileError("field '" + seg + "' not found in descriptor bundle");
                } else {
                    throw CompileError("field '" + seg + "' not found in descriptor bundle");
                }
            }

            // Reserved metrics root check
            if (tag == RESERVED_METRICS_ROOT && result.empty()) {
                throw CompileError(
                    "path starting with 0xFFFE is reserved for engine metrics");
            }

            result.push_back(tag);
            seg.clear();
        } else {
            seg += c;
        }
    }

    // Strict mode: first segment must be a field in the root message
    if (ctx.strict && !result.empty()) {
        auto it = ctx.field_table.find(ctx.root_msg_id);
        if (it != ctx.field_table.end() && !it->second.empty()) {
            if (it->second.find(result[0]) == it->second.end()) {
                // First segment tag not in root message
                throw CompileError(
                    "path '" + raw + "': first segment (tag " + std::to_string(result[0]) +
                    ") is not a field in the root message");
            }
        }
    }

    return result;
}

// ── ScalarKind resolution ─────────────────────────────────────────────────────

static proto_automations_ScalarKind parse_scalar_kind(const std::string& raw) {
    if (raw == "bool")   return proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    if (raw == "int64")  return proto_automations_ScalarKind_SCALAR_KIND_INT64;
    if (raw == "uint64") return proto_automations_ScalarKind_SCALAR_KIND_UINT64;
    if (raw == "double") return proto_automations_ScalarKind_SCALAR_KIND_DOUBLE;
    if (raw == "string") return proto_automations_ScalarKind_SCALAR_KIND_STRING;
    if (raw == "bytes")  return proto_automations_ScalarKind_SCALAR_KIND_BYTES;
    if (raw == "message") return proto_automations_ScalarKind_SCALAR_KIND_MESSAGE;
    if (raw.empty())     return proto_automations_ScalarKind_SCALAR_KIND_BOOL; // default
    throw CompileError("unknown scalar kind: '" + raw + "'");
}

// ── ConstValue → ScalarConst ──────────────────────────────────────────────────

static proto_automations_ScalarConst const_value_to_scalar_const(const ConstValue& cv) {
    proto_automations_ScalarConst sc = proto_automations_ScalarConst_init_zero;
    std::visit([&](auto&& v) {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, bool>) {
            sc.which_kind = proto_automations_ScalarConst_v_bool_tag;
            sc.kind.v_bool = v;
        } else if constexpr (std::is_same_v<T, int64_t>) {
            sc.which_kind = proto_automations_ScalarConst_v_int64_tag;
            sc.kind.v_int64 = v;
        } else if constexpr (std::is_same_v<T, uint64_t>) {
            sc.which_kind = proto_automations_ScalarConst_v_uint64_tag;
            sc.kind.v_uint64 = v;
        } else if constexpr (std::is_same_v<T, double>) {
            sc.which_kind = proto_automations_ScalarConst_v_double_tag;
            sc.kind.v_double = v;
        } else if constexpr (std::is_same_v<T, std::string>) {
            sc.which_kind = proto_automations_ScalarConst_v_string_tag;
            sc.kind.v_string = static_cast<char*>(pb_realloc(nullptr, v.size() + 1));
            if (sc.kind.v_string) {
                std::memcpy(sc.kind.v_string, v.c_str(), v.size() + 1);
            }
        } else if constexpr (std::is_same_v<T, std::vector<uint8_t>>) {
            sc.which_kind = proto_automations_ScalarConst_v_bytes_tag;
            sc.kind.v_bytes = static_cast<pb_bytes_array_t*>(
                pb_realloc(nullptr, PB_BYTES_ARRAY_T_ALLOCSIZE(v.size())));
            if (sc.kind.v_bytes) {
                sc.kind.v_bytes->size = static_cast<pb_size_t>(v.size());
                std::memcpy(sc.kind.v_bytes->bytes, v.data(), v.size());
            }
        }
    }, cv);
    return sc;
}

// ── Append expression node ────────────────────────────────────────────────────

static uint32_t append_expr(proto_automations_ExprNode node, CompileCtx& ctx) {
    uint32_t idx = static_cast<uint32_t>(ctx.expr_nodes.size());
    ctx.expr_nodes.push_back(std::move(node));
    return idx;
}

// ── Expression compilation ────────────────────────────────────────────────────

static uint32_t compile_expr(const ExprSource& src, CompileCtx& ctx) {
    // Determine kind from variant
    if (std::holds_alternative<std::monostate>(src.kind)) {
        // Empty expression → CONST false
        proto_automations_ExprNode node = proto_automations_ExprNode_init_zero;
        node.kind = proto_automations_ExprKind_EXPR_KIND_CONST;
        node.has_const_value = true;
        node.const_value.which_kind = proto_automations_ScalarConst_v_bool_tag;
        node.const_value.kind.v_bool = false;
        return append_expr(node, ctx);
    }

    // String → field_ref or named ref
    if (std::holds_alternative<std::string>(src.kind)) {
        const auto& s = std::get<std::string>(src.kind);

        if (src.op == "ref") {
            // Named reference
            if (!ctx.named_sources || ctx.named_sources->find(s) == ctx.named_sources->end()) {
                throw CompileError("unknown named expression: '" + s + "'");
            }
            ensure_named_compiled(s, ctx);
            proto_automations_ExprNode node = proto_automations_ExprNode_init_zero;
            node.kind = proto_automations_ExprKind_EXPR_KIND_NAMED_REF;
            node.named_ref = static_cast<char*>(pb_realloc(nullptr, s.size() + 1));
            if (node.named_ref) std::memcpy(node.named_ref, s.c_str(), s.size() + 1);
            return append_expr(node, ctx);
        }

        // field_ref
        auto path = resolve_path(s, ctx);
        proto_automations_ExprNode node = proto_automations_ExprNode_init_zero;
        node.kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
        node.field_path_count = static_cast<pb_size_t>(path.size());
        node.field_path = static_cast<uint32_t*>(pb_realloc(nullptr, path.size() * sizeof(uint32_t)));
        if (node.field_path) std::memcpy(node.field_path, path.data(), path.size() * sizeof(uint32_t));
        return append_expr(node, ctx);
    }

    // Constant value
    if (std::holds_alternative<ConstValue>(src.kind)) {
        const auto& cv = std::get<ConstValue>(src.kind);
        proto_automations_ExprNode node = proto_automations_ExprNode_init_zero;
        node.kind = proto_automations_ExprKind_EXPR_KIND_CONST;
        node.has_const_value = true;
        node.const_value = const_value_to_scalar_const(cv);
        return append_expr(node, ctx);
    }

    // Pair (CMP / ARITH)
    if (std::holds_alternative<std::unique_ptr<ExprPair>>(src.kind)) {
        const auto& pair = std::get<std::unique_ptr<ExprPair>>(src.kind);
        uint32_t left  = compile_expr(*pair->left,  ctx);
        uint32_t right = compile_expr(*pair->right, ctx);

        proto_automations_ExprNode node = proto_automations_ExprNode_init_zero;

        static const std::map<std::string, proto_automations_CmpOp> CMP_OPS = {
            {"eq", proto_automations_CmpOp_CMP_OP_EQ},
            {"ne", proto_automations_CmpOp_CMP_OP_NE},
            {"lt", proto_automations_CmpOp_CMP_OP_LT},
            {"le", proto_automations_CmpOp_CMP_OP_LE},
            {"gt", proto_automations_CmpOp_CMP_OP_GT},
            {"ge", proto_automations_CmpOp_CMP_OP_GE},
        };
        static const std::map<std::string, proto_automations_ArithOp> ARITH_OPS = {
            {"add", proto_automations_ArithOp_ARITH_OP_ADD},
            {"sub", proto_automations_ArithOp_ARITH_OP_SUB},
            {"mul", proto_automations_ArithOp_ARITH_OP_MUL},
            {"div", proto_automations_ArithOp_ARITH_OP_DIV},
            {"mod", proto_automations_ArithOp_ARITH_OP_MOD},
        };

        auto cit = CMP_OPS.find(src.op);
        if (cit != CMP_OPS.end()) {
            node.kind = proto_automations_ExprKind_EXPR_KIND_CMP;
            node.cmp_op = cit->second;
        } else {
            auto ait = ARITH_OPS.find(src.op);
            if (ait == ARITH_OPS.end()) throw CompileError("unknown binary op: '" + src.op + "'");
            node.kind = proto_automations_ExprKind_EXPR_KIND_ARITH;
            node.arith_op = ait->second;
        }
        node.child_indices_count = 2;
        node.child_indices = static_cast<uint32_t*>(pb_realloc(nullptr, 2 * sizeof(uint32_t)));
        if (node.child_indices) { node.child_indices[0] = left; node.child_indices[1] = right; }
        return append_expr(node, ctx);
    }

    // Children (AND / OR)
    if (std::holds_alternative<std::unique_ptr<ExprChildren>>(src.kind)) {
        const auto& ch = std::get<std::unique_ptr<ExprChildren>>(src.kind);
        if (ch->children.size() < 2) {
            throw CompileError("'" + src.op + "' requires at least 2 children");
        }
        std::vector<uint32_t> indices;
        for (const auto& child : ch->children) {
            indices.push_back(compile_expr(child, ctx));
        }
        proto_automations_ExprNode node = proto_automations_ExprNode_init_zero;
        node.kind = proto_automations_ExprKind_EXPR_KIND_LOGIC;
        node.logic_op = (src.op == "or") ? proto_automations_LogicOp_LOGIC_OP_OR
                                         : proto_automations_LogicOp_LOGIC_OP_AND;
        node.child_indices_count = static_cast<pb_size_t>(indices.size());
        node.child_indices = static_cast<uint32_t*>(pb_realloc(nullptr, indices.size() * sizeof(uint32_t)));
        if (node.child_indices) std::memcpy(node.child_indices, indices.data(), indices.size() * sizeof(uint32_t));
        return append_expr(node, ctx);
    }

    // Unary (NOT / RISING / FALLING / CHANGED)
    if (std::holds_alternative<std::unique_ptr<ExprSource>>(src.kind)) {
        const auto& child_src = std::get<std::unique_ptr<ExprSource>>(src.kind);
        uint32_t child = compile_expr(*child_src, ctx);

        proto_automations_ExprNode node = proto_automations_ExprNode_init_zero;
        node.child_indices_count = 1;
        node.child_indices = static_cast<uint32_t*>(pb_realloc(nullptr, sizeof(uint32_t)));
        if (node.child_indices) node.child_indices[0] = child;

        if (src.op == "not") {
            node.kind = proto_automations_ExprKind_EXPR_KIND_LOGIC;
            node.logic_op = proto_automations_LogicOp_LOGIC_OP_NOT;
        } else {
            static const std::map<std::string, proto_automations_EdgeKind> EDGE_OPS = {
                {"rising",  proto_automations_EdgeKind_EDGE_KIND_RISING},
                {"falling", proto_automations_EdgeKind_EDGE_KIND_FALLING},
                {"changed", proto_automations_EdgeKind_EDGE_KIND_CHANGED},
            };
            auto eit = EDGE_OPS.find(src.op);
            if (eit == EDGE_OPS.end()) throw CompileError("unknown unary op: '" + src.op + "'");
            node.kind = proto_automations_ExprKind_EXPR_KIND_EDGE;
            node.edge_kind = eit->second;
        }
        return append_expr(node, ctx);
    }

    // HELD / FOR_DURATION
    if (std::holds_alternative<std::unique_ptr<HeldExprSource>>(src.kind)) {
        const auto& held = std::get<std::unique_ptr<HeldExprSource>>(src.kind);
        uint32_t child = compile_expr(*held->child, ctx);
        proto_automations_ExprNode node = proto_automations_ExprNode_init_zero;
        node.kind = proto_automations_ExprKind_EXPR_KIND_FOR_DURATION;
        node.duration_ms = held->for_ms;
        node.child_indices_count = 1;
        node.child_indices = static_cast<uint32_t*>(pb_realloc(nullptr, sizeof(uint32_t)));
        if (node.child_indices) node.child_indices[0] = child;
        return append_expr(node, ctx);
    }

    // WINDOW
    if (std::holds_alternative<std::unique_ptr<WindowExprSource>>(src.kind)) {
        const auto& win = std::get<std::unique_ptr<WindowExprSource>>(src.kind);
        uint32_t child = compile_expr(*win->child, ctx);

        static const std::map<std::string, proto_automations_AggrKind> AGGR_KINDS = {
            {"min",   proto_automations_AggrKind_AGGR_KIND_MIN},
            {"max",   proto_automations_AggrKind_AGGR_KIND_MAX},
            {"avg",   proto_automations_AggrKind_AGGR_KIND_AVG},
            {"count", proto_automations_AggrKind_AGGR_KIND_COUNT},
            {"sum",   proto_automations_AggrKind_AGGR_KIND_SUM},
        };
        auto ait = AGGR_KINDS.find(win->agg);
        proto_automations_AggrKind aggr = (ait != AGGR_KINDS.end())
            ? ait->second : proto_automations_AggrKind_AGGR_KIND_AVG;

        proto_automations_ExprNode node = proto_automations_ExprNode_init_zero;
        node.kind = proto_automations_ExprKind_EXPR_KIND_WINDOW;
        node.window_ms = win->ms;
        node.aggr_kind = aggr;
        node.child_indices_count = 1;
        node.child_indices = static_cast<uint32_t*>(pb_realloc(nullptr, sizeof(uint32_t)));
        if (node.child_indices) node.child_indices[0] = child;
        return append_expr(node, ctx);
    }

    throw CompileError("unhandled ExprSource kind in compile_expr");
}

// ── Named expression management ───────────────────────────────────────────────

static void ensure_named_compiled(const std::string& name, CompileCtx& ctx) {
    if (ctx.named_compiled.count(name)) return;
    if (ctx.named_in_progress.count(name)) {
        throw CompileError("cycle detected in named expression '" + name + "'");
    }
    if (!ctx.named_sources) throw CompileError("no named expressions registered");
    auto it = ctx.named_sources->find(name);
    if (it == ctx.named_sources->end()) {
        throw CompileError("unknown named expression: '" + name + "'");
    }
    ctx.named_in_progress.insert(name);
    uint32_t root_node = compile_expr(it->second, ctx);
    ctx.named_in_progress.erase(name);
    ctx.named_compiled[name] = root_node;

    // Add NamedExpr entry
    proto_automations_NamedExpr ne = proto_automations_NamedExpr_init_zero;
    ne.name = static_cast<char*>(pb_realloc(nullptr, name.size() + 1));
    if (ne.name) std::memcpy(ne.name, name.c_str(), name.size() + 1);
    ne.root_node = root_node;
    ctx.named_exprs.push_back(ne);
}

// ── Message descriptor compilation ───────────────────────────────────────────

struct CompiledMessage {
    proto_automations_MessageDescriptor desc = proto_automations_MessageDescriptor_init_zero;
    std::vector<proto_automations_FieldDescriptor> fields;
};

static CompiledMessage compile_message(const MessageSource& m,
                                        const DescriptorBundle& bundle) {
    CompiledMessage cm;
    try {

    // Resolve message id: symbolic name → msg_id annotation, or integer literal
    bool all_digits = !m.id.empty() && std::all_of(m.id.begin(), m.id.end(), ::isdigit);
    if (all_digits) {
        cm.desc.id = static_cast<uint32_t>(std::stoul(m.id));
    } else {
        const MessageInfo* mi = bundle.find_message(m.id);
        if (!mi) throw CompileError("message '" + m.id + "' not found in descriptor bundle");
        if (mi->msg_id == 0) {
            throw CompileError("message '" + m.id + "' has no (proto_automations.msg_id) annotation");
        }
        cm.desc.id = static_cast<uint32_t>(mi->msg_id);
    }

    // Optional doc name
    if (!m.name.empty()) {
        cm.desc.name = static_cast<char*>(pb_realloc(nullptr, m.name.size() + 1));
        if (cm.desc.name) std::memcpy(cm.desc.name, m.name.c_str(), m.name.size() + 1);
    }

    // Fields
    for (const auto& f : m.fields) {
        proto_automations_FieldDescriptor fd = proto_automations_FieldDescriptor_init_zero;

        // Resolve tag: symbolic name or integer
        bool tag_digits = !f.tag.empty() && std::all_of(f.tag.begin(), f.tag.end(), ::isdigit);
        if (tag_digits) {
            fd.tag = static_cast<uint32_t>(std::stoul(f.tag));
        } else {
            // Look up in bundle
            const MessageInfo* mi = (all_digits ? nullptr : bundle.find_message(m.id));
            if (mi) {
                const FieldInfo* fi = bundle.find_field(*mi, f.tag);
                if (fi) {
                    fd.tag = fi->tag;
                    // If kind not specified in YAML, use bundle kind
                    if (f.kind.empty()) {
                        fd.kind = parse_scalar_kind(fi->kind);
                    } else {
                        fd.kind = parse_scalar_kind(f.kind);
                    }
                } else {
                    throw CompileError("field '" + f.tag + "' not found in message '" + m.id + "'");
                }
            } else {
                // Fallback: search global_field_tags
                auto git = bundle.global_field_tags.find(f.tag);
                if (git != bundle.global_field_tags.end()) {
                    fd.tag = git->second;
                    fd.kind = parse_scalar_kind(f.kind.empty() ? "bool" : f.kind);
                } else {
                    throw CompileError("field '" + f.tag + "' not found in descriptor bundle");
                }
            }
        }
        // If tag was numeric, just use the stated kind (default bool)
        if (tag_digits) {
            fd.kind = parse_scalar_kind(f.kind.empty() ? "bool" : f.kind);
        }
        fd.repeated = f.repeated;

        // Store display name: explicit alias (f.name) preferred; fall back to the
        // symbolic tag identifier (f.tag when non-numeric) so the decompiler can
        // reverse tag→name without relying on the global bundle search.
        {
            const std::string& stored = f.name.empty() ? (tag_digits ? f.name : f.tag) : f.name;
            if (!stored.empty()) {
                fd.name = static_cast<char*>(pb_realloc(nullptr, stored.size() + 1));
                if (fd.name) std::memcpy(fd.name, stored.c_str(), stored.size() + 1);
            }
        }

        cm.fields.push_back(fd);
    }

    cm.desc.fields_count = static_cast<pb_size_t>(cm.fields.size());
    cm.desc.fields = cm.fields.empty() ? nullptr : cm.fields.data();
    return cm;
    } catch (...) {
        // CompiledMessage is a POD with no destructor; free names allocated
        // before the throw so a partially-built cm doesn't leak on error paths.
        pb_free(cm.desc.name);
        for (auto& fd : cm.fields) pb_free(fd.name);
        throw;
    }
}

// ── Held value compilation ────────────────────────────────────────────────────

static proto_automations_HeldValueBinding compile_held_value(
    const HeldValueSource& hv, CompileCtx& ctx,
    std::set<std::string>& output_keys)
{
    auto source_path = resolve_path(hv.source, ctx);
    // Output path may be synthetic (not in root message) — skip strict-mode check
    bool saved_strict = ctx.strict;
    ctx.strict = false;
    auto output_path = resolve_path(hv.output, ctx);
    ctx.strict = saved_strict;

    if (source_path.empty()) throw CompileError("held_value source path must not be empty");
    if (output_path.empty()) throw CompileError("held_value output path must not be empty");
    if (source_path.size() > MAX_HELD_PATH_DEPTH) {
        throw CompileError("held_value source path depth exceeds maximum " + std::to_string(MAX_HELD_PATH_DEPTH));
    }
    if (output_path.size() > MAX_HELD_PATH_DEPTH) {
        throw CompileError("held_value output path depth exceeds maximum " + std::to_string(MAX_HELD_PATH_DEPTH));
    }
    if (source_path == output_path) {
        throw CompileError("held_value source_path and output_path must differ");
    }
    // Duplicate output check — use string key
    std::string output_key;
    for (uint32_t t : output_path) output_key += std::to_string(t) + ".";
    if (output_keys.count(output_key)) {
        throw CompileError("held_value output path is used by multiple bindings");
    }
    output_keys.insert(output_key);
    if (hv.hold_ms == 0) throw CompileError("held_value hold_ms must be greater than 0");

    proto_automations_HeldValueBinding hb = proto_automations_HeldValueBinding_init_zero;
    hb.source_path_count = static_cast<pb_size_t>(source_path.size());
    hb.source_path = static_cast<uint32_t*>(pb_realloc(nullptr, source_path.size() * sizeof(uint32_t)));
    if (hb.source_path) std::memcpy(hb.source_path, source_path.data(), source_path.size() * sizeof(uint32_t));
    hb.output_path_count = static_cast<pb_size_t>(output_path.size());
    hb.output_path = static_cast<uint32_t*>(pb_realloc(nullptr, output_path.size() * sizeof(uint32_t)));
    if (hb.output_path) std::memcpy(hb.output_path, output_path.data(), output_path.size() * sizeof(uint32_t));
    hb.hold_ms = hv.hold_ms;
    return hb;
}

// ── Action compilation ────────────────────────────────────────────────────────

static proto_automations_Action compile_action(const ActionSource& a, CompileCtx& ctx,
                                                const std::map<uint32_t, std::string>& msg_id_to_name) {
    proto_automations_Action act = proto_automations_Action_init_zero;

    if (!a.call.empty()) {
        act.which_kind = proto_automations_Action_call_handler_tag;
        auto& ch = act.kind.call_handler;
        ch.name = static_cast<char*>(pb_realloc(nullptr, a.call.size() + 1));
        if (ch.name) std::memcpy(ch.name, a.call.c_str(), a.call.size() + 1);

        if (!a.args.empty()) {
            ch.args_count = static_cast<pb_size_t>(a.args.size());
            ch.args = static_cast<proto_automations_ScalarConst*>(
                pb_realloc(nullptr, a.args.size() * sizeof(proto_automations_ScalarConst)));
            if (ch.args) {
                for (size_t i = 0; i < a.args.size(); ++i) {
                    ch.args[i] = const_value_to_scalar_const(a.args[i]);
                }
            }
        }
        return act;
    }

    if (a.emit) {
        act.which_kind = proto_automations_Action_emit_message_tag;
        auto& em = act.kind.emit_message;

        // Resolve message id for emit
        const std::string& msg_name = a.emit->message;
        bool all_digits = !msg_name.empty() && std::all_of(msg_name.begin(), msg_name.end(), ::isdigit);
        if (all_digits) {
            em.message_id = static_cast<uint32_t>(std::stoul(msg_name));
        } else {
            const MessageInfo* mi = ctx.bundle.find_message(msg_name);
            if (!mi || mi->msg_id == 0) {
                throw CompileError("emit message '" + msg_name + "' not found or missing msg_id");
            }
            em.message_id = static_cast<uint32_t>(mi->msg_id);
        }

        if (!a.emit->assigns.empty()) {
            em.assigns_count = static_cast<pb_size_t>(a.emit->assigns.size());
            em.assigns = static_cast<proto_automations_FieldAssign*>(
                pb_realloc(nullptr, a.emit->assigns.size() * sizeof(proto_automations_FieldAssign)));
            if (em.assigns) {
                for (size_t i = 0; i < a.emit->assigns.size(); ++i) {
                    auto& fa_src = a.emit->assigns[i];
                    auto& fa_dst = em.assigns[i];
                    fa_dst = proto_automations_FieldAssign_init_zero;
                    auto path = resolve_path(fa_src.path, ctx);
                    fa_dst.path_count = static_cast<pb_size_t>(path.size());
                    fa_dst.path = static_cast<uint32_t*>(pb_realloc(nullptr, path.size() * sizeof(uint32_t)));
                    if (fa_dst.path) std::memcpy(fa_dst.path, path.data(), path.size() * sizeof(uint32_t));
                    fa_dst.has_value = true;
                    fa_dst.value = const_value_to_scalar_const(fa_src.value);
                }
            }
        }
        return act;
    }

    if (a.set) {
        act.which_kind = proto_automations_Action_set_state_tag;
        auto& ss = act.kind.set_state;
        auto path = resolve_path(a.set->path, ctx);
        ss.path_count = static_cast<pb_size_t>(path.size());
        ss.path = static_cast<uint32_t*>(pb_realloc(nullptr, path.size() * sizeof(uint32_t)));
        if (ss.path) std::memcpy(ss.path, path.data(), path.size() * sizeof(uint32_t));
        ss.value_expr = compile_expr(a.set->value, ctx);
        return act;
    }

    throw CompileError("action must have 'call', 'emit', or 'set'");
}

// ── Trigger compilation ───────────────────────────────────────────────────────

static proto_automations_Trigger compile_trigger(
    const TriggerSource& t, CompileCtx& ctx,
    const std::map<uint32_t, std::string>& msg_id_to_name)
{
    proto_automations_Trigger tr = proto_automations_Trigger_init_zero;
    tr.condition_root = compile_expr(t.when, ctx);

    // Fire mode
    if (t.fire.empty() || t.fire == "edge") {
        tr.fire_mode = proto_automations_FireMode_FIRE_MODE_EDGE;
    } else if (t.fire == "level") {
        tr.fire_mode = proto_automations_FireMode_FIRE_MODE_LEVEL;
    } else {
        throw CompileError("unknown fire mode: '" + t.fire + "'");
    }
    tr.min_interval_ms = t.min_interval_ms;

    if (t.actions.empty()) {
        throw CompileError("trigger must have at least one action");
    }
    tr.actions_count = static_cast<pb_size_t>(t.actions.size());
    tr.actions = static_cast<proto_automations_Action*>(
        pb_realloc(nullptr, t.actions.size() * sizeof(proto_automations_Action)));
    if (tr.actions) {
        for (size_t i = 0; i < t.actions.size(); ++i) {
            tr.actions[i] = compile_action(t.actions[i], ctx, msg_id_to_name);
        }
    }
    return tr;
}

// ── Public entry: compile ─────────────────────────────────────────────────────

// RAII owner for the nanopb pointer fields held by compile()'s local vectors.
// Frees them on any scope exit — success or thrown CompileError — mirroring how
// CompileCtx's destructor owns the expr_node/named_expr allocations. Without this,
// a CompileError thrown mid-assembly leaks the already-built message/trigger/
// held_value allocations (the previous explicit cleanup only ran on success).
namespace {
struct OwnedSpecParts {
    std::vector<CompiledMessage>& messages;
    std::vector<proto_automations_Trigger>& triggers;
    std::vector<proto_automations_HeldValueBinding>& held_values;
    ~OwnedSpecParts() {
        for (auto& tr : triggers) {
            for (pb_size_t i = 0; i < tr.actions_count; ++i) {
                auto& act = tr.actions[i];
                if (act.which_kind == proto_automations_Action_call_handler_tag) {
                    pb_free(act.kind.call_handler.name);
                    pb_free(act.kind.call_handler.args);
                } else if (act.which_kind == proto_automations_Action_emit_message_tag) {
                    if (act.kind.emit_message.assigns) {
                        for (pb_size_t j = 0; j < act.kind.emit_message.assigns_count; ++j) {
                            pb_free(act.kind.emit_message.assigns[j].path);
                        }
                        pb_free(act.kind.emit_message.assigns);
                    }
                } else if (act.which_kind == proto_automations_Action_set_state_tag) {
                    pb_free(act.kind.set_state.path);
                }
            }
            pb_free(tr.actions);
        }
        for (auto& hb : held_values) {
            pb_free(hb.source_path);
            pb_free(hb.output_path);
        }
        for (auto& cm : messages) {
            pb_free(cm.desc.name);
            for (auto& fd : cm.fields) {
                pb_free(fd.name);
            }
        }
    }
};
} // namespace

CompileResult compile(const SpecSource& spec, const DescriptorBundle& bundle) {
    CompileResult result;
    // NOTE: CompileError propagates as an exception.
    // Success: result.error is empty and result.bytes is valid.
    // Failure: CompileError is thrown (result is not returned).
    // TODO: improve RAII cleanup for partially-constructed trigger/msg allocations on throw.
    {
        CompileCtx ctx{bundle};
        ctx.strict = spec.strict;

        // Locals owning nanopb pointer fields; freed via the guard on any exit
        // (success or thrown CompileError), so partially-built specs don't leak.
        std::vector<CompiledMessage> compiled_msgs;
        std::vector<proto_automations_Trigger> triggers;
        std::vector<proto_automations_HeldValueBinding> held_values;
        OwnedSpecParts owned{compiled_msgs, triggers, held_values};

        // ── Compile message descriptors ──────────────────────────────────────
        compiled_msgs.reserve(spec.messages.size());
        for (const auto& m : spec.messages) {
            compiled_msgs.push_back(compile_message(m, bundle));
        }

        // Build field_table for strict-mode checking
        for (const auto& cm : compiled_msgs) {
            std::set<uint32_t> tags;
            for (const auto& fd : cm.fields) tags.insert(fd.tag);
            ctx.field_table[cm.desc.id] = std::move(tags);
        }

        // ── Resolve root message id ──────────────────────────────────────────
        bool root_is_num = !spec.root.empty() && std::all_of(spec.root.begin(), spec.root.end(), ::isdigit);
        if (root_is_num) {
            ctx.root_msg_id = static_cast<uint32_t>(std::stoul(spec.root));
        } else {
            const MessageInfo* mi = bundle.find_message(spec.root);
            if (!mi || mi->msg_id == 0) {
                throw CompileError("root message '" + spec.root + "' not found or missing msg_id");
            }
            ctx.root_msg_id = static_cast<uint32_t>(mi->msg_id);
        }

        // Verify root_msg_id is in declared messages
        bool root_found = false;
        for (const auto& cm : compiled_msgs) {
            if (cm.desc.id == ctx.root_msg_id) { root_found = true; break; }
        }
        if (!root_found) {
            throw CompileError("root message id " + std::to_string(ctx.root_msg_id) +
                               " not found in declared messages");
        }

        // ── Register named expr sources ──────────────────────────────────────
        ctx.named_sources = &spec.named;

        // Compile all named exprs up-front
        for (const auto& [name, _] : spec.named) {
            ensure_named_compiled(name, ctx);
        }

        // ── Build msg_id → name map for decompile hints ──────────────────────
        std::map<uint32_t, std::string> msg_id_to_name;
        for (const auto& m : spec.messages) {
            bool is_num = !m.id.empty() && std::all_of(m.id.begin(), m.id.end(), ::isdigit);
            uint32_t id = is_num ? static_cast<uint32_t>(std::stoul(m.id))
                                 : static_cast<uint32_t>(bundle.find_message(m.id)->msg_id);
            msg_id_to_name[id] = m.id;
        }

        // ── Compile triggers ─────────────────────────────────────────────────
        triggers.reserve(spec.triggers.size());
        for (const auto& t : spec.triggers) {
            triggers.push_back(compile_trigger(t, ctx, msg_id_to_name));
        }

        // ── Compile held values ──────────────────────────────────────────────
        std::set<std::string> output_keys;
        for (const auto& hv : spec.held_values) {
            held_values.push_back(compile_held_value(hv, ctx, output_keys));
        }

        // ── Assemble AutomationSpec ──────────────────────────────────────────
        proto_automations_AutomationSpec as = proto_automations_AutomationSpec_init_zero;

        // messages
        std::vector<proto_automations_MessageDescriptor> msg_descs;
        for (auto& cm : compiled_msgs) {
            msg_descs.push_back(cm.desc);
        }
        as.messages_count    = static_cast<pb_size_t>(msg_descs.size());
        as.messages          = msg_descs.empty() ? nullptr : msg_descs.data();
        as.root_msg_id       = ctx.root_msg_id;

        // expr_nodes
        as.expr_nodes_count  = static_cast<pb_size_t>(ctx.expr_nodes.size());
        as.expr_nodes        = ctx.expr_nodes.empty() ? nullptr : ctx.expr_nodes.data();

        // named_exprs
        as.named_exprs_count = static_cast<pb_size_t>(ctx.named_exprs.size());
        as.named_exprs       = ctx.named_exprs.empty() ? nullptr : ctx.named_exprs.data();

        // triggers
        as.triggers_count    = static_cast<pb_size_t>(triggers.size());
        as.triggers          = triggers.empty() ? nullptr : triggers.data();

        // held_values
        as.held_values_count = static_cast<pb_size_t>(held_values.size());
        as.held_values       = held_values.empty() ? nullptr : held_values.data();

        // Encode to bytes
        result.bytes.resize(65536);
        pb_ostream_t ostream = pb_ostream_from_buffer(result.bytes.data(), result.bytes.size());
        if (!pb_encode(&ostream, proto_automations_AutomationSpec_fields, &as)) {
            // Try with a larger buffer
            result.bytes.resize(512 * 1024);
            ostream = pb_ostream_from_buffer(result.bytes.data(), result.bytes.size());
            if (!pb_encode(&ostream, proto_automations_AutomationSpec_fields, &as)) {
                throw CompileError("failed to encode AutomationSpec");
            }
        }
        result.bytes.resize(ostream.bytes_written);

        // `owned` (and ctx) free all nanopb pointer fields as this scope unwinds.
    }

    return result;
}

} // namespace proto_automations::compiler
