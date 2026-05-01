#pragma once

#include "proto_automations/decoder.hpp"
#include "proto_automations/value.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace proto_automations {

/** Encode a message body (fields only) from leaf paths -> Value scalars / nested_wire blobs. */
class Encoder {
public:
    bool encode_message(const DecoderTable& table, std::uint32_t msg_id,
                        const std::vector<std::pair<std::vector<std::uint32_t>, Value>>& assigns,
                        std::vector<std::uint8_t>& out, std::string& err) const;

private:
    static void append_varint(std::vector<std::uint8_t>& out, std::uint64_t v);
    static void append_tag(std::vector<std::uint8_t>& out, std::uint32_t field_num, int wire_type);
    bool encode_scalar_field(std::vector<std::uint8_t>& out, const FieldDesc& fd, const Value& v,
                             std::string& err) const;

    bool encode_assign_at(const DecoderTable& table, const MessageDesc& desc,
                          const std::vector<std::uint32_t>& path, std::size_t path_index,
                          const Value& leaf, std::vector<std::uint8_t>& out, std::string& err) const;
};

} // namespace proto_automations
