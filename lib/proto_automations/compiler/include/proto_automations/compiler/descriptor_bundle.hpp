#pragma once
#include "error.hpp"
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace proto_automations::compiler {

// Describes a single field as parsed from the FileDescriptorSet.
struct FieldInfo {
    uint32_t    tag  = 0;
    std::string name;
    std::string kind;    // "bool"|"int64"|"uint64"|"double"|"string"|"bytes"|"message"
    bool        repeated = false;
    std::string nested_msg_name; // only when kind == "message"
};

// Describes a single message as parsed from the FileDescriptorSet.
struct MessageInfo {
    std::string          full_name; // e.g. "fixtures.ButtonMsg"
    std::string          local_name; // e.g. "ButtonMsg"
    int32_t              msg_id = 0; // from (proto_automations.msg_id) option; 0 = not set
    std::vector<FieldInfo> fields;
};

// Indexed view of a FileDescriptorSet, used to resolve YAML symbolic names
// to numeric message IDs and field tags.
//
// Loaded from the binary output of:
//   protoc --descriptor_set_out=<path> --include_imports <file.proto>
struct DescriptorBundle {
    // Load and parse a FileDescriptorSet from raw bytes.
    // Throws CompileError if the bytes are malformed or contain duplicate msg_ids.
    static DescriptorBundle from_bytes(const uint8_t* data, size_t len);

    // Resolve a message by local or fully-qualified name.
    // Returns nullptr when not found.
    const MessageInfo* find_message(const std::string& name) const;

    // Resolve a message that must have a (proto_automations.msg_id) annotation.
    // Throws CompileError when not found or when msg_id is absent.
    const MessageInfo& require_message(const std::string& name) const;

    // Resolve a field by name within a message.
    // Returns nullptr when not found.
    const FieldInfo* find_field(const MessageInfo& msg, const std::string& field_name) const;

    // All messages in the bundle, keyed by local name.
    std::map<std::string, MessageInfo> messages;

    // Deduplicated map of field name → tag, across all messages.
    // Populated for quick path-segment lookup during compilation.
    std::map<std::string, uint32_t> global_field_tags;
};

} // namespace proto_automations::compiler
