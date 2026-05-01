#include "proto_automations/encoder.hpp"

#include <cstring>

namespace proto_automations {

void Encoder::append_varint(std::vector<std::uint8_t>& out, std::uint64_t v) {
    while (v >= 0x80) {
        out.push_back(static_cast<std::uint8_t>((v & 0x7F) | 0x80));
        v >>= 7;
    }
    out.push_back(static_cast<std::uint8_t>(v));
}

void Encoder::append_tag(std::vector<std::uint8_t>& out, std::uint32_t field_num, int wire_type) {
    std::uint64_t tag = (static_cast<std::uint64_t>(field_num) << 3) | static_cast<unsigned>(wire_type & 7);
    append_varint(out, tag);
}

bool Encoder::encode_scalar_field(std::vector<std::uint8_t>& out, const FieldDesc& fd, const Value& v,
                                  std::string& err) const {
    switch (fd.kind) {
    case ScalarKindWire::kBool: {
        append_tag(out, fd.tag, 0);
        bool b = v.as_bool();
        append_varint(out, b ? 1 : 0);
        return true;
    }
    case ScalarKindWire::kInt64: {
        append_tag(out, fd.tag, 0);
        std::int64_t x = 0;
        if (v.kind == ValueKind::kInt64)
            x = v.i64;
        else if (v.kind == ValueKind::kUint64)
            x = static_cast<std::int64_t>(v.u64);
        else if (v.kind == ValueKind::kDouble)
            x = static_cast<std::int64_t>(v.d);
        else {
            err = "encode int64: bad value kind";
            return false;
        }
        append_varint(out, static_cast<std::uint64_t>(x));
        return true;
    }
    case ScalarKindWire::kUint64: {
        append_tag(out, fd.tag, 0);
        std::uint64_t x = 0;
        if (v.kind == ValueKind::kUint64)
            x = v.u64;
        else if (v.kind == ValueKind::kInt64)
            x = static_cast<std::uint64_t>(v.i64);
        else if (v.kind == ValueKind::kDouble)
            x = static_cast<std::uint64_t>(v.d);
        else {
            err = "encode uint64: bad value kind";
            return false;
        }
        append_varint(out, x);
        return true;
    }
    case ScalarKindWire::kDouble: {
        append_tag(out, fd.tag, 1);
        double d = v.kind == ValueKind::kDouble ? v.d : v.as_number();
        std::uint64_t bits = 0;
        std::memcpy(&bits, &d, 8);
        for (int i = 0; i < 8; ++i)
            out.push_back(static_cast<std::uint8_t>((bits >> (8 * i)) & 0xFF));
        return true;
    }
    case ScalarKindWire::kString: {
        append_tag(out, fd.tag, 2);
        const std::string& s = v.str;
        append_varint(out, s.size());
        out.insert(out.end(), s.begin(), s.end());
        return true;
    }
    case ScalarKindWire::kBytes:
    case ScalarKindWire::kMessage: {
        append_tag(out, fd.tag, 2);
        const auto& b = v.bytes;
        append_varint(out, b.size());
        out.insert(out.end(), b.begin(), b.end());
        return true;
    }
    }
    err = "bad field kind for encode";
    return false;
}

bool Encoder::encode_assign_at(const DecoderTable& table, const MessageDesc& desc,
                               const std::vector<std::uint32_t>& path, std::size_t path_index,
                               const Value& leaf, std::vector<std::uint8_t>& out,
                               std::string& err) const {
    if (path_index >= path.size()) {
        err = "empty path";
        return false;
    }
    std::uint32_t tag = path[path_index];
    const FieldDesc* fd = Decoder::find_field(desc, tag);
    if (!fd) {
        err = "unknown tag in path";
        return false;
    }

    if (path_index + 1 == path.size()) {
        return encode_scalar_field(out, *fd, leaf, err);
    }

    if (fd->kind != ScalarKindWire::kMessage) {
        err = "path continues through non-message";
        return false;
    }
    const MessageDesc* nested = table.find_message(fd->nested_msg_id);
    if (!nested) {
        err = "unknown nested msg id";
        return false;
    }

    std::vector<std::uint8_t> inner;
    if (!encode_assign_at(table, *nested, path, path_index + 1, leaf, inner, err))
        return false;

    Value blob = Value::Bytes(std::move(inner));
    FieldDesc synthetic = *fd;
    synthetic.kind = ScalarKindWire::kMessage;
    return encode_scalar_field(out, synthetic, blob, err);
}

bool Encoder::encode_message(
    const DecoderTable& table, std::uint32_t msg_id,
    const std::vector<std::pair<std::vector<std::uint32_t>, Value>>& assigns,
    std::vector<std::uint8_t>& out, std::string& err) const {
    out.clear();
    const MessageDesc* md = table.find_message(msg_id);
    if (!md) {
        err = "encode: unknown message";
        return false;
    }
    for (const auto& pr : assigns) {
        if (!encode_assign_at(table, *md, pr.first, 0, pr.second, out, err))
            return false;
    }
    return true;
}

} // namespace proto_automations
