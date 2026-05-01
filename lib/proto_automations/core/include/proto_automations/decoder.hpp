#pragma once

#include "proto_automations/value.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace proto_automations {

enum class ScalarKindWire : std::uint8_t {
    kBool = 0,
    kInt64 = 1,
    kUint64 = 2,
    kDouble = 3,
    kString = 4,
    kBytes = 5,
    kMessage = 6,
};

struct FieldDesc {
    std::uint32_t tag = 0;
    ScalarKindWire kind = ScalarKindWire::kBool;
    bool repeated = false;
    std::uint32_t nested_msg_id = 0;
};

struct MessageDesc {
    std::uint32_t id = 0;
    std::vector<FieldDesc> fields;
    /** tag -> field (first match); built by DecoderTable */
};

class DecoderTable {
public:
    void clear();
    void add_message(MessageDesc msg);
    const MessageDesc* find_message(std::uint32_t id) const;

private:
    std::map<std::uint32_t, MessageDesc> by_id_;
};

/**
 * Decode one protobuf message payload using descriptor table (nested MESSAGE kinds resolved by id).
 */
class Decoder {
public:
    bool decode_root(const DecoderTable& table, std::uint32_t root_msg_id, const std::uint8_t* data,
                     std::size_t len, Value& out_message, std::string& err);

    static const FieldDesc* find_field(const MessageDesc& desc, std::uint32_t tag_num);

private:
    bool decode_message(const DecoderTable& table, const MessageDesc& desc, const std::uint8_t* data,
                        std::size_t len, Value& out_fields, std::string& err);

    static bool read_varint(const std::uint8_t*& p, const std::uint8_t* end, std::uint64_t& out);
    static bool skip_field(const std::uint8_t*& p, const std::uint8_t* end, int wire_type,
                           std::string& err);
    bool decode_single_scalar(const DecoderTable& table, ScalarKindWire kind,
                              std::uint32_t nested_msg_id, int wire_type, const std::uint8_t*& p,
                              const std::uint8_t* end, Value& out, std::string& err);
};

} // namespace proto_automations
