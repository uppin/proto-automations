#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace proto_automations::compiler {

// ── Scalar constants ──────────────────────────────────────────────────────────

using ConstValue = std::variant<
    bool,
    int64_t,
    uint64_t,
    double,
    std::string,
    std::vector<uint8_t>
>;

// ── Expressions ───────────────────────────────────────────────────────────────

struct ExprSource;

struct ExprPair {
    std::unique_ptr<ExprSource> left;
    std::unique_ptr<ExprSource> right;
};

struct ExprChildren {
    std::vector<ExprSource> children;
};

struct HeldExprSource {
    std::unique_ptr<ExprSource> child;
    uint64_t for_ms = 0;
};

struct WindowExprSource {
    std::unique_ptr<ExprSource> child;
    uint64_t ms  = 0;
    std::string agg; // "min"|"max"|"avg"|"count"|"sum"
};

struct ExprSource {
    std::variant<
        std::monostate,                // unset
        std::string,                   // field_ref or ref — distinguished by is_ref
        ConstValue,                    // const
        std::unique_ptr<ExprPair>,     // eq/ne/lt/le/gt/ge/add/sub/mul/div/mod
        std::unique_ptr<ExprChildren>, // and/or
        std::unique_ptr<ExprSource>,   // not/rising/falling/changed
        std::unique_ptr<HeldExprSource>,
        std::unique_ptr<WindowExprSource>
    > kind;

    // Discriminators for string variants
    enum class StringKind { FieldRef, Field, Ref } string_kind = StringKind::FieldRef;

    // Operator tag — populated for binary/unary ops to avoid one-per-op struct
    // e.g. "eq","ne","gt","ge","lt","le","add","sub","mul","div","mod","and","or","not",
    //      "rising","falling","changed"
    std::string op;
};

// ── Field / message descriptors (as written in YAML) ─────────────────────────

struct FieldSource {
    std::string tag;          // symbolic name or numeric string
    std::string name;         // optional alias
    std::string kind;         // "bool"|"int64"|"uint64"|"double"|"string"|"bytes"|"message"|""
    bool repeated     = false;
    std::string nested_msg_id; // only when kind == "message"
};

struct MessageSource {
    std::string id;           // symbolic name or numeric string
    std::string name;         // optional doc name
    std::vector<FieldSource> fields;
};

// ── Actions ───────────────────────────────────────────────────────────────────

struct FieldAssignSource {
    std::string path;
    ConstValue  value;
};

struct EmitSource {
    std::string message;
    std::vector<FieldAssignSource> assigns;
};

struct SetStateSource {
    std::string path;
    ExprSource  value;
};

struct ActionSource {
    // Exactly one is populated
    std::string             call; // CallHandlerAction name (non-empty → call)
    std::vector<ConstValue> args;
    std::unique_ptr<EmitSource>     emit;
    std::unique_ptr<SetStateSource> set;
};

// ── Trigger ───────────────────────────────────────────────────────────────────

struct TriggerSource {
    ExprSource when;
    std::string fire = "edge"; // "edge"|"level"
    uint64_t min_interval_ms = 0;
    std::vector<ActionSource> actions;
};

// ── Held value binding ────────────────────────────────────────────────────────

struct HeldValueSource {
    std::string source;
    std::string output;
    uint64_t hold_ms = 0;
};

// ── Top-level spec ────────────────────────────────────────────────────────────

struct SpecSource {
    std::string name;
    std::string description;
    std::vector<MessageSource> messages;
    std::string root;
    std::map<std::string, ExprSource> named;
    std::vector<TriggerSource> triggers;
    std::vector<HeldValueSource> held_values;
    bool strict = true;
};

} // namespace proto_automations::compiler
