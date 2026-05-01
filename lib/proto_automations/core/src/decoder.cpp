#include "proto_automations/decoder.hpp"

#include <cstring>

namespace proto_automations {

void DecoderTable::clear() {
    by_id_.clear();
}

void DecoderTable::add_message(MessageDesc msg) {
    by_id_[msg.id] = std::move(msg);
}

const MessageDesc* DecoderTable::find_message(std::uint32_t id) const {
    auto it = by_id_.find(id);
    if (it == by_id_.end())
        return nullptr;
    return &it->second;
}

const FieldDesc* Decoder::find_field(const MessageDesc& desc, std::uint32_t tag_num) {
    for (const auto& f : desc.fields) {
        if (f.tag == tag_num)
            return &f;
    }
    return nullptr;
}

bool Decoder::read_varint(const std::uint8_t*& p, const std::uint8_t* end, std::uint64_t& out) {
    out = 0;
    int shift = 0;
    while (p < end && shift <= 63) {
        std::uint8_t b = *p++;
        out |= static_cast<std::uint64_t>(b & 0x7F) << shift;
        if ((b & 0x80) == 0)
            return true;
        shift += 7;
    }
    return false;
}

bool Decoder::skip_field(const std::uint8_t*& p, const std::uint8_t* end, int wire_type,
                         std::string& err) {
    switch (wire_type) {
    case 0: {
        std::uint64_t dummy;
        return read_varint(p, end, dummy);
    }
    case 1:
        if (end - p < 8) {
            err = "truncated fixed64";
            return false;
        }
        p += 8;
        return true;
    case 2: {
        std::uint64_t len = 0;
        if (!read_varint(p, end, len))
            return false;
        if (static_cast<std::size_t>(end - p) < len) {
            err = "truncated length-delimited";
            return false;
        }
        p += static_cast<std::size_t>(len);
        return true;
    }
    case 5:
        if (end - p < 4) {
            err = "truncated fixed32";
            return false;
        }
        p += 4;
        return true;
    default:
        err = "unknown wire type";
        return false;
    }
}

bool Decoder::decode_single_scalar(const DecoderTable& table, ScalarKindWire kind,
                                   std::uint32_t nested_msg_id, int wire_type,
                                   const std::uint8_t*& p, const std::uint8_t* end, Value& out,
                                   std::string& err) {
    switch (kind) {
    case ScalarKindWire::kBool:
    case ScalarKindWire::kInt64:
    case ScalarKindWire::kUint64:
        if (wire_type != 0) {
            err = "expected varint";
            return false;
        }
        {
            std::uint64_t v = 0;
            if (!read_varint(p, end, v))
                return false;
            if (kind == ScalarKindWire::kBool)
                out = Value::Bool(v != 0);
            else if (kind == ScalarKindWire::kUint64)
                out = Value::Uint64(v);
            else
                out = Value::Int64(static_cast<std::int64_t>(v));
        }
        return true;

    case ScalarKindWire::kDouble: {
        if (wire_type != 1) {
            err = "expected fixed64 for double";
            return false;
        }
        if (end - p < 8) {
            err = "truncated double";
            return false;
        }
        double d = 0;
        std::memcpy(&d, p, 8);
        p += 8;
        out = Value::Double(d);
        return true;
    }
    case ScalarKindWire::kString:
    case ScalarKindWire::kBytes:
        if (wire_type != 2) {
            err = "expected length-delimited";
            return false;
        }
        {
            std::uint64_t len = 0;
            if (!read_varint(p, end, len))
                return false;
            if (static_cast<std::size_t>(end - p) < len) {
                err = "truncated string/bytes";
                return false;
            }
            const std::uint8_t* s = p;
            p += static_cast<std::size_t>(len);
            if (kind == ScalarKindWire::kString)
                out = Value::String(std::string(reinterpret_cast<const char*>(s),
                                                reinterpret_cast<const char*>(s) + len));
            else
                out = Value::Bytes(std::vector<std::uint8_t>(s, s + len));
        }
        return true;

    case ScalarKindWire::kMessage:
        if (wire_type != 2) {
            err = "expected length-delimited submessage";
            return false;
        }
        {
            std::uint64_t len = 0;
            if (!read_varint(p, end, len))
                return false;
            if (static_cast<std::size_t>(end - p) < len) {
                err = "truncated submessage";
                return false;
            }
            const MessageDesc* nested = table.find_message(nested_msg_id);
            if (!nested) {
                err = "unknown nested message id";
                return false;
            }
            Value nested_val = Value::Message({});
            const std::uint8_t* sub = p;
            p += static_cast<std::size_t>(len);
            if (!decode_message(table, *nested, sub, static_cast<std::size_t>(len), nested_val, err))
                return false;
            out = std::move(nested_val);
        }
        return true;
    }
    err = "bad scalar kind";
    return false;
}

bool Decoder::decode_message(const DecoderTable& table, const MessageDesc& desc,
                             const std::uint8_t* data, std::size_t len, Value& out,
                             std::string& err) {
    out = Value::Message({});
    const std::uint8_t* p = data;
    const std::uint8_t* end = data + len;

    while (p < end) {
        std::uint64_t tag = 0;
        if (!read_varint(p, end, tag)) {
            err = "invalid tag varint";
            return false;
        }
        std::uint32_t field_num = static_cast<std::uint32_t>(tag >> 3);
        int wire_type = static_cast<int>(tag & 7);

        const FieldDesc* fd = find_field(desc, field_num);
        if (!fd) {
            if (!skip_field(p, end, wire_type, err))
                return false;
            continue;
        }

        Value piece;
        if (!decode_single_scalar(table, fd->kind, fd->nested_msg_id, wire_type, p, end, piece, err))
            return false;

        if (fd->repeated) {
            auto& slot = out.fields[field_num];
            if (slot.kind != ValueKind::kRepeated) {
                slot = Value::Repeated({});
            }
            slot.items.push_back(std::move(piece));
        } else {
            out.fields[field_num] = std::move(piece);
        }
    }

    if (p != end) {
        err = "junk after message";
        return false;
    }
    return true;
}

bool Decoder::decode_root(const DecoderTable& table, std::uint32_t root_msg_id,
                          const std::uint8_t* data, std::size_t len, Value& out_message,
                          std::string& err) {
    const MessageDesc* md = table.find_message(root_msg_id);
    if (!md) {
        err = "root message id not in descriptor table";
        return false;
    }
    return decode_message(table, *md, data, len, out_message, err);
}

} // namespace proto_automations
