#include "proto_automations/value.hpp"

#include <cmath>
#include <limits>

namespace proto_automations {

Value Value::Bool(bool v) {
    Value x;
    x.kind = ValueKind::kBool;
    x.b = v;
    return x;
}

Value Value::Int64(std::int64_t v) {
    Value x;
    x.kind = ValueKind::kInt64;
    x.i64 = v;
    return x;
}

Value Value::Uint64(std::uint64_t v) {
    Value x;
    x.kind = ValueKind::kUint64;
    x.u64 = v;
    return x;
}

Value Value::Double(double v) {
    Value x;
    x.kind = ValueKind::kDouble;
    x.d = v;
    return x;
}

Value Value::String(std::string v) {
    Value x;
    x.kind = ValueKind::kString;
    x.str = std::move(v);
    return x;
}

Value Value::Bytes(std::vector<std::uint8_t> v) {
    Value x;
    x.kind = ValueKind::kBytes;
    x.bytes = std::move(v);
    return x;
}

Value Value::Message(std::map<std::uint32_t, Value> f) {
    Value x;
    x.kind = ValueKind::kMessage;
    x.fields = std::move(f);
    return x;
}

Value Value::Repeated(std::vector<Value> it) {
    Value x;
    x.kind = ValueKind::kRepeated;
    x.items = std::move(it);
    return x;
}

bool Value::as_bool() const {
    switch (kind) {
    case ValueKind::kBool:
        return b;
    case ValueKind::kInt64:
        return i64 != 0;
    case ValueKind::kUint64:
        return u64 != 0;
    case ValueKind::kDouble:
        return d != 0.0;
    case ValueKind::kString:
        return !str.empty();
    case ValueKind::kBytes:
        return !bytes.empty();
    case ValueKind::kMessage:
        return !fields.empty();
    case ValueKind::kRepeated:
        return !items.empty();
    }
    return false;
}

double Value::as_number() const {
    switch (kind) {
    case ValueKind::kBool:
        return b ? 1.0 : 0.0;
    case ValueKind::kInt64:
        return static_cast<double>(i64);
    case ValueKind::kUint64:
        return static_cast<double>(u64);
    case ValueKind::kDouble:
        return d;
    case ValueKind::kString:
        return static_cast<double>(str.size());
    case ValueKind::kBytes:
        return static_cast<double>(bytes.size());
    default:
        return std::numeric_limits<double>::quiet_NaN();
    }
}

bool Value::operator==(const Value& o) const {
    if (kind != o.kind)
        return false;
    switch (kind) {
    case ValueKind::kBool:
        return b == o.b;
    case ValueKind::kInt64:
        return i64 == o.i64;
    case ValueKind::kUint64:
        return u64 == o.u64;
    case ValueKind::kDouble:
        return d == o.d || (std::isnan(d) && std::isnan(o.d));
    case ValueKind::kString:
        return str == o.str;
    case ValueKind::kBytes:
        return bytes == o.bytes;
    case ValueKind::kMessage:
        return fields == o.fields;
    case ValueKind::kRepeated:
        return items == o.items;
    }
    return false;
}

} // namespace proto_automations
