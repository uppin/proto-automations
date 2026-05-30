#include "proto_automations/compiler/yaml_io.hpp"

// Suppress rapidyaml warnings — vendored code
#ifdef __clang__
#  pragma clang diagnostic push
#  pragma clang diagnostic ignored "-Wshadow"
#  pragma clang diagnostic ignored "-Wconversion"
#  pragma clang diagnostic ignored "-Wfloat-conversion"
#  pragma clang diagnostic ignored "-Wunused-parameter"
#endif
#ifdef __GNUC__
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Wshadow"
#  pragma GCC diagnostic ignored "-Wconversion"
#  pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#include "ryml_all.hpp"
#ifdef __clang__
#  pragma clang diagnostic pop
#endif
#ifdef __GNUC__
#  pragma GCC diagnostic pop
#endif

#include <sstream>
#include <cstdio>

namespace proto_automations::compiler {

// ── Forward declarations ──────────────────────────────────────────────────────
static ExprSource  parse_expr(const ryml::ConstNodeRef& node);
static ConstValue  parse_const(const ryml::ConstNodeRef& node);
static ActionSource parse_action(const ryml::ConstNodeRef& node);
static TriggerSource parse_trigger(const ryml::ConstNodeRef& node);
static HeldValueSource parse_held_value(const ryml::ConstNodeRef& node);
static MessageSource parse_message(const ryml::ConstNodeRef& node);
static FieldSource parse_field(const ryml::ConstNodeRef& node);

// ── ryml helpers ──────────────────────────────────────────────────────────────

static std::string node_str(const ryml::ConstNodeRef& node) {
    if (node.has_val()) {
        auto v = node.val();
        return std::string(v.str, v.len);
    }
    return {};
}

static bool node_has_key(const ryml::ConstNodeRef& node, const char* key) {
    if (!node.is_map()) return false;
    return node.has_child(ryml::to_csubstr(key));
}

static ryml::ConstNodeRef node_child(const ryml::ConstNodeRef& node, const char* key) {
    return node[ryml::to_csubstr(key)];
}

// Returns true if val looks like an integer (no dot, no e/E, no alpha).
static bool looks_like_integer(const std::string& s) {
    if (s.empty()) return false;
    size_t start = 0;
    if (s[0] == '-' || s[0] == '+') ++start;
    if (start >= s.size()) return false;
    for (size_t i = start; i < s.size(); ++i) {
        char c = s[i];
        if (c < '0' || c > '9') return false;
    }
    return true;
}

// Returns true if val looks like a floating-point literal (has digit, dot or e/E, no alpha).
static bool looks_like_float(const std::string& s) {
    if (s.empty()) return false;
    size_t start = 0;
    if (s[0] == '-' || s[0] == '+') ++start;
    bool has_dot = false, has_e = false, has_digit = false;
    for (size_t i = start; i < s.size(); ++i) {
        char c = s[i];
        if (c >= '0' && c <= '9') { has_digit = true; continue; }
        if (c == '.' && !has_dot && !has_e) { has_dot = true; continue; }
        if ((c == 'e' || c == 'E') && has_digit && !has_e) { has_e = true; continue; }
        if ((c == '+' || c == '-') && has_e) continue;  // exponent sign
        return false;  // unknown char (letter, etc.) → not a float literal
    }
    return has_digit && (has_dot || has_e);
}

// Returns true if val looks like a bool literal.
static bool looks_like_bool(const std::string& s) {
    return s == "true" || s == "false" || s == "True" || s == "False";
}

// Returns true if a field-ref path string would be misread as a number literal
// when emitted unquoted in YAML (e.g. "2" → integer, "17.30" → float).
// Such paths must be quoted so the parser treats them as field refs.
static bool path_needs_quoting(const std::string& s) {
    return looks_like_integer(s) || looks_like_float(s);
}

// ── Expression parsing ────────────────────────────────────────────────────────

// Parse a bare scalar (string/int/bool) or mapping.
static ExprSource parse_expr(const ryml::ConstNodeRef& node) {
    ExprSource e;

    if (node.is_val() || node.is_keyval()) {
        std::string s = node_str(node);
        bool is_quoted = node.is_val_quoted();

        // Quoted strings are always field_refs / paths (user's explicit intent).
        if (is_quoted) {
            e.string_kind = ExprSource::StringKind::FieldRef;
            e.kind = s;
            return e;
        }

        // Unquoted scalars: apply type disambiguation rules.

        // Boolean literal
        if (looks_like_bool(s)) {
            bool v = (s == "true" || s == "True");
            e.op = "const";
            e.kind = ConstValue{v};
            return e;
        }

        // Floating-point literal → double const (e.g. 100.0, 1.5e3)
        // (unquoted only — quoted strings are paths, handled above)
        if (looks_like_float(s)) {
            try {
                double v = std::stod(s);
                e.op = "const";
                e.kind = ConstValue{v};
                return e;
            } catch (...) {
                // fall through
            }
        }

        // Integer literal → int64
        if (looks_like_integer(s)) {
            try {
                int64_t v = std::stoll(s);
                e.op = "const";
                e.kind = ConstValue{v};
                return e;
            } catch (...) {
                // fall through to field_ref
            }
        }

        // Dotted path or identifier → field_ref
        e.string_kind = ExprSource::StringKind::FieldRef;
        e.kind = s;
        return e;
    }

    if (!node.is_map()) {
        throw CompileError("expression must be a scalar or mapping");
    }

    // ── Typed constant wrappers ───────────────────────────────────────────────
    if (node_has_key(node, "double")) {
        std::string s = node_str(node_child(node, "double"));
        double v = std::stod(s);
        e.op = "const";
        e.kind = ConstValue{v};
        return e;
    }
    if (node_has_key(node, "int")) {
        std::string s = node_str(node_child(node, "int"));
        int64_t v = std::stoll(s);
        e.op = "const";
        e.kind = ConstValue{v};
        return e;
    }
    if (node_has_key(node, "uint")) {
        std::string s = node_str(node_child(node, "uint"));
        uint64_t v = std::stoull(s);
        e.op = "const";
        e.kind = ConstValue{v};
        return e;
    }
    if (node_has_key(node, "bool")) {
        std::string s = node_str(node_child(node, "bool"));
        bool v = (s == "true" || s == "True" || s == "1");
        e.op = "const";
        e.kind = ConstValue{v};
        return e;
    }
    if (node_has_key(node, "string")) {
        std::string s = node_str(node_child(node, "string"));
        e.op = "const";
        e.kind = ConstValue{s};
        return e;
    }

    // ── Named ref ────────────────────────────────────────────────────────────
    if (node_has_key(node, "ref")) {
        std::string name = node_str(node_child(node, "ref"));
        e.string_kind = ExprSource::StringKind::Ref;
        e.kind = name;
        e.op = "ref";
        return e;
    }

    // ── Explicit field ────────────────────────────────────────────────────────
    if (node_has_key(node, "field")) {
        std::string name = node_str(node_child(node, "field"));
        e.string_kind = ExprSource::StringKind::Field;
        e.kind = name;
        return e;
    }

    // ── Comparison (2 children) ───────────────────────────────────────────────
    for (const char* op : {"eq", "ne", "lt", "le", "gt", "ge"}) {
        if (node_has_key(node, op)) {
            auto arr = node_child(node, op);
            if (!arr.is_seq() || arr.num_children() != 2) {
                throw CompileError(std::string("'") + op + "' requires exactly 2 child expressions");
            }
            auto pair = std::make_unique<ExprPair>();
            pair->left  = std::make_unique<ExprSource>(parse_expr(arr[0]));
            pair->right = std::make_unique<ExprSource>(parse_expr(arr[1]));
            e.op   = op;
            e.kind = std::move(pair);
            return e;
        }
    }

    // ── Arithmetic (2 children) ───────────────────────────────────────────────
    for (const char* op : {"add", "sub", "mul", "div", "mod"}) {
        if (node_has_key(node, op)) {
            auto arr = node_child(node, op);
            if (!arr.is_seq() || arr.num_children() != 2) {
                throw CompileError(std::string("'") + op + "' requires exactly 2 child expressions");
            }
            auto pair = std::make_unique<ExprPair>();
            pair->left  = std::make_unique<ExprSource>(parse_expr(arr[0]));
            pair->right = std::make_unique<ExprSource>(parse_expr(arr[1]));
            e.op   = op;
            e.kind = std::move(pair);
            return e;
        }
    }

    // ── Logic: and / or ───────────────────────────────────────────────────────
    for (const char* op : {"and", "or"}) {
        if (node_has_key(node, op)) {
            auto arr = node_child(node, op);
            if (!arr.is_seq() || arr.num_children() < 2) {
                throw CompileError(std::string("'") + op + "' requires at least 2 child expressions");
            }
            auto children = std::make_unique<ExprChildren>();
            for (auto child : arr) {
                children->children.push_back(parse_expr(child));
            }
            e.op   = op;
            e.kind = std::move(children);
            return e;
        }
    }

    // ── Logic: not ───────────────────────────────────────────────────────────
    if (node_has_key(node, "not")) {
        auto val = node_child(node, "not");
        ExprSource child;
        if (val.is_seq()) {
            if (val.num_children() != 1) {
                throw CompileError("'not' requires exactly 1 child");
            }
            child = parse_expr(val[0]);
        } else {
            child = parse_expr(val);
        }
        e.op   = "not";
        e.kind = std::make_unique<ExprSource>(std::move(child));
        return e;
    }

    // ── Edge detection (1 child) ──────────────────────────────────────────────
    for (const char* op : {"rising", "falling", "changed"}) {
        if (node_has_key(node, op)) {
            auto val = node_child(node, op);
            ExprSource child;
            if (val.is_seq()) {
                if (val.num_children() != 1) {
                    throw CompileError(std::string("'") + op + "' requires exactly 1 child");
                }
                child = parse_expr(val[0]);
            } else {
                child = parse_expr(val);
            }
            e.op   = op;
            e.kind = std::make_unique<ExprSource>(std::move(child));
            return e;
        }
    }

    // ── FOR_DURATION: held ────────────────────────────────────────────────────
    if (node_has_key(node, "held")) {
        auto val = node_child(node, "held");
        ExprSource child;
        if (val.is_seq()) {
            if (val.num_children() != 1) {
                throw CompileError("'held' requires exactly 1 child");
            }
            child = parse_expr(val[0]);
        } else {
            child = parse_expr(val);
        }
        uint64_t for_ms = 0;
        if (node_has_key(node, "for_ms")) {
            std::string s = node_str(node_child(node, "for_ms"));
            for_ms = static_cast<uint64_t>(std::stoull(s));
        }
        auto held = std::make_unique<HeldExprSource>();
        held->child  = std::make_unique<ExprSource>(std::move(child));
        held->for_ms = for_ms;
        e.op   = "held";
        e.kind = std::move(held);
        return e;
    }

    // ── WINDOW ────────────────────────────────────────────────────────────────
    if (node_has_key(node, "window")) {
        auto val = node_child(node, "window");
        ExprSource child = parse_expr(val);
        uint64_t ms = 0;
        if (node_has_key(node, "ms")) {
            std::string s = node_str(node_child(node, "ms"));
            ms = static_cast<uint64_t>(std::stoull(s));
        }
        std::string agg = "avg";
        if (node_has_key(node, "agg")) {
            agg = node_str(node_child(node, "agg"));
        }
        auto win = std::make_unique<WindowExprSource>();
        win->child = std::make_unique<ExprSource>(std::move(child));
        win->ms    = ms;
        win->agg   = agg;
        e.op   = "window";
        e.kind = std::move(win);
        return e;
    }

    throw CompileError("unrecognised expression object");
}

// ── Constant parsing ──────────────────────────────────────────────────────────

static ConstValue parse_const(const ryml::ConstNodeRef& node) {
    if (node.is_val() || node.is_keyval()) {
        std::string s = node_str(node);
        if (looks_like_bool(s)) return ConstValue{s == "true" || s == "True"};
        if (looks_like_integer(s)) {
            try { return ConstValue{std::stoll(s)}; } catch (...) {}
        }
        return ConstValue{s};
    }
    if (!node.is_map()) throw CompileError("constant must be a scalar or mapping");

    if (node_has_key(node, "double")) {
        std::string s = node_str(node_child(node, "double"));
        return ConstValue{std::stod(s)};
    }
    if (node_has_key(node, "int")) {
        std::string s = node_str(node_child(node, "int"));
        return ConstValue{static_cast<int64_t>(std::stoll(s))};
    }
    if (node_has_key(node, "uint")) {
        std::string s = node_str(node_child(node, "uint"));
        return ConstValue{static_cast<uint64_t>(std::stoull(s))};
    }
    if (node_has_key(node, "bool")) {
        std::string s = node_str(node_child(node, "bool"));
        return ConstValue{s == "true" || s == "True" || s == "1"};
    }
    if (node_has_key(node, "string")) {
        std::string s = node_str(node_child(node, "string"));
        return ConstValue{s};
    }
    throw CompileError("cannot parse as scalar constant");
}

// ── Field / message parsing ───────────────────────────────────────────────────

static FieldSource parse_field(const ryml::ConstNodeRef& node) {
    if (!node.is_map()) throw CompileError("each field must be a mapping");
    FieldSource f;
    if (!node_has_key(node, "tag")) throw CompileError("field missing required 'tag'");
    f.tag = node_str(node_child(node, "tag"));
    if (node_has_key(node, "name"))  f.name = node_str(node_child(node, "name"));
    if (node_has_key(node, "kind"))  f.kind = node_str(node_child(node, "kind"));
    if (node_has_key(node, "repeated")) {
        std::string s = node_str(node_child(node, "repeated"));
        f.repeated = (s == "true" || s == "True");
    }
    if (node_has_key(node, "nested_msg_id")) f.nested_msg_id = node_str(node_child(node, "nested_msg_id"));
    return f;
}

static MessageSource parse_message(const ryml::ConstNodeRef& node) {
    if (!node.is_map()) throw CompileError("each message must be a mapping");
    if (!node_has_key(node, "id")) throw CompileError("message missing required field 'id'");
    MessageSource m;
    m.id = node_str(node_child(node, "id"));
    if (node_has_key(node, "name")) m.name = node_str(node_child(node, "name"));
    if (node_has_key(node, "fields")) {
        auto fields = node_child(node, "fields");
        if (fields.is_seq()) {
            for (auto f : fields) {
                m.fields.push_back(parse_field(f));
            }
        }
    }
    return m;
}

// ── Action parsing ────────────────────────────────────────────────────────────

static ActionSource parse_action(const ryml::ConstNodeRef& node) {
    if (!node.is_map()) throw CompileError("each action must be a mapping");
    ActionSource a;

    if (node_has_key(node, "call")) {
        a.call = node_str(node_child(node, "call"));
        if (node_has_key(node, "args")) {
            auto args = node_child(node, "args");
            if (args.is_seq()) {
                for (auto arg : args) {
                    a.args.push_back(parse_const(arg));
                }
            }
        }
        return a;
    }

    if (node_has_key(node, "emit")) {
        auto emit_node = node_child(node, "emit");
        auto emit = std::make_unique<EmitSource>();
        if (node_has_key(emit_node, "message")) {
            emit->message = node_str(node_child(emit_node, "message"));
        }
        if (node_has_key(emit_node, "assigns")) {
            auto assigns = node_child(emit_node, "assigns");
            if (assigns.is_seq()) {
                for (auto fa_node : assigns) {
                    FieldAssignSource fa;
                    if (node_has_key(fa_node, "path"))  fa.path = node_str(node_child(fa_node, "path"));
                    if (node_has_key(fa_node, "value")) fa.value = parse_const(node_child(fa_node, "value"));
                    emit->assigns.push_back(std::move(fa));
                }
            }
        }
        a.emit = std::move(emit);
        return a;
    }

    if (node_has_key(node, "set")) {
        auto set_node = node_child(node, "set");
        auto set = std::make_unique<SetStateSource>();
        if (node_has_key(set_node, "path"))  set->path = node_str(node_child(set_node, "path"));
        if (node_has_key(set_node, "value")) set->value = parse_expr(node_child(set_node, "value"));
        a.set = std::move(set);
        return a;
    }

    throw CompileError("action must have 'call', 'emit', or 'set'");
}

// ── Trigger parsing ───────────────────────────────────────────────────────────

static TriggerSource parse_trigger(const ryml::ConstNodeRef& node) {
    if (!node.is_map()) throw CompileError("each trigger must be a mapping");
    if (!node_has_key(node, "when")) throw CompileError("trigger missing required field 'when'");
    TriggerSource t;
    t.when = parse_expr(node_child(node, "when"));
    if (node_has_key(node, "fire")) t.fire = node_str(node_child(node, "fire"));
    if (node_has_key(node, "min_interval_ms")) {
        std::string s = node_str(node_child(node, "min_interval_ms"));
        t.min_interval_ms = static_cast<uint64_t>(std::stoull(s));
    }
    if (!node_has_key(node, "do")) throw CompileError("trigger missing required field 'do' (at least one action)");
    auto do_node = node_child(node, "do");
    if (!do_node.is_seq() || do_node.num_children() == 0) {
        throw CompileError("trigger 'do' must be a non-empty sequence of actions");
    }
    for (auto a : do_node) {
        t.actions.push_back(parse_action(a));
    }
    return t;
}

// ── Held value parsing ────────────────────────────────────────────────────────

static HeldValueSource parse_held_value(const ryml::ConstNodeRef& node) {
    if (!node.is_map()) throw CompileError("each held_value must be a mapping");
    HeldValueSource hv;
    if (node_has_key(node, "source")) hv.source = node_str(node_child(node, "source"));
    if (node_has_key(node, "output")) hv.output = node_str(node_child(node, "output"));
    if (node_has_key(node, "hold_ms")) {
        std::string s = node_str(node_child(node, "hold_ms"));
        hv.hold_ms = static_cast<uint64_t>(std::stoull(s));
    }
    return hv;
}

// ── Public API: parse_yaml ────────────────────────────────────────────────────

SpecSource parse_yaml(const std::string& yaml_text) {
    // rapidyaml requires non-const mutable buffer for in-situ parsing;
    // we use the parse-in-place form with a copy.
    std::string buf = yaml_text;
    ryml::Tree tree;
    try {
        tree = ryml::parse_in_place(ryml::to_substr(buf));
    } catch (const std::exception& ex) {
        throw CompileError(std::string("YAML parse error: ") + ex.what());
    }

    ryml::ConstNodeRef root = tree.rootref();
    if (!root.is_map()) throw CompileError("spec must be a YAML mapping");

    SpecSource spec;

    // ── name / description ────────────────────────────────────────────────
    if (node_has_key(root, "name"))        spec.name        = node_str(node_child(root, "name"));
    if (node_has_key(root, "description")) spec.description = node_str(node_child(root, "description"));

    // ── messages ──────────────────────────────────────────────────────────
    if (!node_has_key(root, "messages")) throw CompileError("spec must declare at least one message");
    auto msgs = node_child(root, "messages");
    if (!msgs.is_seq() || msgs.num_children() == 0) throw CompileError("spec must declare at least one message");
    for (auto m : msgs) {
        spec.messages.push_back(parse_message(m));
    }

    // ── root ──────────────────────────────────────────────────────────────
    if (!node_has_key(root, "root")) throw CompileError("spec must declare a root message id");
    spec.root = node_str(node_child(root, "root"));

    // ── strict ────────────────────────────────────────────────────────────
    spec.strict = true;
    if (node_has_key(root, "strict")) {
        std::string s = node_str(node_child(root, "strict"));
        spec.strict = !(s == "false" || s == "False" || s == "0");
    }

    // ── named ─────────────────────────────────────────────────────────────
    if (node_has_key(root, "named")) {
        auto named = node_child(root, "named");
        if (named.is_map()) {
            for (auto child : named) {
                std::string key;
                auto k = child.key();
                key = std::string(k.str, k.len);
                spec.named[key] = parse_expr(child);
            }
        }
    }

    // ── triggers ──────────────────────────────────────────────────────────
    if (node_has_key(root, "triggers")) {
        auto triggers = node_child(root, "triggers");
        if (triggers.is_seq()) {
            for (auto t : triggers) {
                spec.triggers.push_back(parse_trigger(t));
            }
        }
    }

    // ── held_values ───────────────────────────────────────────────────────
    if (node_has_key(root, "held_values")) {
        auto hvs = node_child(root, "held_values");
        if (hvs.is_seq()) {
            for (auto hv : hvs) {
                spec.held_values.push_back(parse_held_value(hv));
            }
        }
    }

    return spec;
}

// ── Emit helpers ──────────────────────────────────────────────────────────────

static std::string emit_const_value(const ConstValue& cv) {
    return std::visit([](auto&& v) -> std::string {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, bool>) {
            return v ? "true" : "false";
        } else if constexpr (std::is_same_v<T, int64_t>) {
            return std::to_string(v);
        } else if constexpr (std::is_same_v<T, uint64_t>) {
            // Use explicit typed wrapper so re-parse stays uint64 (bare integer → int64).
            return std::string("{uint: ") + std::to_string(v) + "}";
        } else if constexpr (std::is_same_v<T, double>) {
            // always use explicit wrapper to avoid ambiguity on re-parse
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.17g", v);
            return std::string("{double: ") + buf + "}";
        } else if constexpr (std::is_same_v<T, std::string>) {
            return v;
        } else {
            return "~";
        }
    }, cv);
}

// Forward declaration for recursive emit_expr
static std::string emit_expr(const ExprSource& e, int indent);

static std::string indent_str(int n) { return std::string(static_cast<size_t>(n * 2), ' '); }

static std::string emit_expr_inline(const ExprSource& e) {
    // Emit expression in inline form when possible
    if (std::holds_alternative<std::monostate>(e.kind)) return "~";

    if (std::holds_alternative<std::string>(e.kind)) {
        const auto& s = std::get<std::string>(e.kind);
        if (e.op == "ref") return "{ref: " + s + "}";
        // Quote paths that look numeric/float-like so they re-parse as field refs,
        // not as integer or float constants (e.g. "2" → "\"2\"", "17.30" → "\"17.30\"").
        if (path_needs_quoting(s)) return "\"" + s + "\"";
        return s;
    }

    if (std::holds_alternative<ConstValue>(e.kind)) {
        const auto& cv = std::get<ConstValue>(e.kind);
        return emit_const_value(cv);
    }

    // For complex expressions, fall back to multiline
    return emit_expr(e, 0);
}

static std::string emit_expr(const ExprSource& e, int indent) {
    if (std::holds_alternative<std::monostate>(e.kind)) return "~";

    // String: field_ref or named ref
    if (std::holds_alternative<std::string>(e.kind)) {
        const auto& s = std::get<std::string>(e.kind);
        if (e.op == "ref") return "{ref: " + s + "}";
        if (path_needs_quoting(s)) return "\"" + s + "\"";
        return s;
    }

    // Constant
    if (std::holds_alternative<ConstValue>(e.kind)) {
        return emit_const_value(std::get<ConstValue>(e.kind));
    }

    const std::string ind = indent_str(indent);

    // Pair ops (CMP / ARITH)
    if (std::holds_alternative<std::unique_ptr<ExprPair>>(e.kind)) {
        const auto& pair = std::get<std::unique_ptr<ExprPair>>(e.kind);
        std::string l = emit_expr_inline(*pair->left);
        std::string r = emit_expr_inline(*pair->right);
        return "{" + e.op + ": [" + l + ", " + r + "]}";
    }

    // Children ops (AND / OR)
    if (std::holds_alternative<std::unique_ptr<ExprChildren>>(e.kind)) {
        const auto& ch = std::get<std::unique_ptr<ExprChildren>>(e.kind);
        std::string result = "{" + e.op + ": [";
        for (size_t i = 0; i < ch->children.size(); ++i) {
            if (i > 0) result += ", ";
            result += emit_expr_inline(ch->children[i]);
        }
        result += "]}";
        return result;
    }

    // Unary ops (NOT / RISING / FALLING / CHANGED)
    if (std::holds_alternative<std::unique_ptr<ExprSource>>(e.kind)) {
        const auto& child = std::get<std::unique_ptr<ExprSource>>(e.kind);
        return "{" + e.op + ": " + emit_expr_inline(*child) + "}";
    }

    // HELD / FOR_DURATION
    if (std::holds_alternative<std::unique_ptr<HeldExprSource>>(e.kind)) {
        const auto& held = std::get<std::unique_ptr<HeldExprSource>>(e.kind);
        std::string child_s = emit_expr_inline(*held->child);
        return "{held: " + child_s + ", for_ms: " + std::to_string(held->for_ms) + "}";
    }

    // WINDOW
    if (std::holds_alternative<std::unique_ptr<WindowExprSource>>(e.kind)) {
        const auto& win = std::get<std::unique_ptr<WindowExprSource>>(e.kind);
        std::string child_s = emit_expr_inline(*win->child);
        return "{window: " + child_s + ", ms: " + std::to_string(win->ms) + ", agg: " + win->agg + "}";
    }

    return "~";
}

static std::string emit_const_as_yaml(const ConstValue& cv) {
    return std::visit([](auto&& v) -> std::string {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, bool>) {
            return std::string("{bool: ") + (v ? "true" : "false") + "}";
        } else if constexpr (std::is_same_v<T, int64_t>) {
            return std::to_string(v);
        } else if constexpr (std::is_same_v<T, uint64_t>) {
            return std::string("{uint: ") + std::to_string(v) + "}";
        } else if constexpr (std::is_same_v<T, double>) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.17g", v);
            return std::string("{double: ") + buf + "}";
        } else if constexpr (std::is_same_v<T, std::string>) {
            return v;
        } else {
            return "~";
        }
    }, cv);
}

// ── Public API: emit_yaml ─────────────────────────────────────────────────────

std::string emit_yaml(const SpecSource& spec) {
    std::ostringstream out;

    if (!spec.name.empty()) out << "name: " << spec.name << "\n";
    if (!spec.description.empty()) out << "description: " << spec.description << "\n";

    // messages
    out << "messages:\n";
    for (auto& m : spec.messages) {
        out << "  - id: " << m.id << "\n";
        if (!m.name.empty() && m.name != m.id) out << "    name: " << m.name << "\n";
        if (!m.fields.empty()) {
            out << "    fields:\n";
            for (auto& f : m.fields) {
                out << "      - tag: " << f.tag;
                if (!f.name.empty()) out << "\n        name: " << f.name;
                if (!f.kind.empty() && f.kind != "bool") out << "\n        kind: " << f.kind;
                if (f.repeated) out << "\n        repeated: true";
                out << "\n";
            }
        } else {
            out << "    fields: []\n";
        }
    }
    out << "root: " << spec.root << "\n";
    if (!spec.strict) out << "strict: false\n";

    // named
    if (!spec.named.empty()) {
        out << "named:\n";
        for (auto& [name, expr] : spec.named) {
            out << "  " << name << ": " << emit_expr(expr, 1) << "\n";
        }
    }

    // triggers
    if (!spec.triggers.empty()) {
        out << "triggers:\n";
        for (auto& t : spec.triggers) {
            out << "  - when: " << emit_expr(t.when, 2) << "\n";
            if (!t.fire.empty() && t.fire != "edge") out << "    fire: " << t.fire << "\n";
            if (t.min_interval_ms > 0) out << "    min_interval_ms: " << t.min_interval_ms << "\n";
            out << "    do:\n";
            for (auto& a : t.actions) {
                if (!a.call.empty()) {
                    out << "      - call: " << a.call << "\n";
                    if (!a.args.empty()) {
                        out << "        args: [";
                        for (size_t i = 0; i < a.args.size(); ++i) {
                            if (i > 0) out << ", ";
                            out << emit_const_as_yaml(a.args[i]);
                        }
                        out << "]\n";
                    }
                } else if (a.emit) {
                    out << "      - emit:\n";
                    out << "          message: " << a.emit->message << "\n";
                    if (!a.emit->assigns.empty()) {
                        out << "          assigns:\n";
                        for (auto& fa : a.emit->assigns) {
                            out << "            - path: " << fa.path << "\n";
                            out << "              value: " << emit_const_as_yaml(fa.value) << "\n";
                        }
                    }
                } else if (a.set) {
                    out << "      - set:\n";
                    out << "          path: " << a.set->path << "\n";
                    out << "          value: " << emit_expr(a.set->value, 5) << "\n";
                }
            }
        }
    }

    // held_values
    if (!spec.held_values.empty()) {
        out << "held_values:\n";
        for (auto& hv : spec.held_values) {
            out << "  - source: " << hv.source << "\n";
            out << "    output: \"" << hv.output << "\"\n";
            out << "    hold_ms: " << hv.hold_ms << "\n";
        }
    }

    return out.str();
}

} // namespace proto_automations::compiler
