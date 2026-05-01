#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace proto_automations {

enum class ValueKind {
    kBool,
    kInt64,
    kUint64,
    kDouble,
    kString,
    kBytes,
    kMessage,
    kRepeated,
};

/** Typed runtime value matching decoded protobuf fields (tree via kMessage / kRepeated). */
struct Value {
    ValueKind kind = ValueKind::kBool;
    bool b = false;
    int64_t i64 = 0;
    uint64_t u64 = 0;
    double d = 0;
    std::string str;
    std::vector<std::uint8_t> bytes;
    /** Singular MESSAGE or container per tag; repeated fields use kRepeated under their tag. */
    std::map<std::uint32_t, Value> fields;
    std::vector<Value> items;

    static Value Bool(bool v);
    static Value Int64(std::int64_t v);
    static Value Uint64(std::uint64_t v);
    static Value Double(double v);
    static Value String(std::string v);
    static Value Bytes(std::vector<std::uint8_t> v);
    static Value Message(std::map<std::uint32_t, Value> f);
    static Value Repeated(std::vector<Value> it);

    bool as_bool() const;
    double as_number() const; // coercion for comparisons / arithmetic

    bool operator==(const Value& o) const;
};

} // namespace proto_automations
