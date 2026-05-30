#include "proto_automations/compiler/descriptor_bundle.hpp"

#include <pb.h>
#include <pb_decode.h>

#include <cstring>

namespace proto_automations::compiler {

// ── Proto wire-format field numbers we care about ────────────────────────────
// google.protobuf.FileDescriptorSet
static constexpr uint32_t FDS_file          = 1;  // repeated FileDescriptorProto

// google.protobuf.FileDescriptorProto
static constexpr uint32_t FDP_name          = 1;  // string
static constexpr uint32_t FDP_package       = 2;  // string
static constexpr uint32_t FDP_message_type  = 4;  // repeated DescriptorProto

// google.protobuf.DescriptorProto
static constexpr uint32_t DP_name           = 1;  // string
static constexpr uint32_t DP_field          = 2;  // repeated FieldDescriptorProto
static constexpr uint32_t DP_nested_type    = 3;  // repeated DescriptorProto
static constexpr uint32_t DP_options        = 7;  // MessageOptions

// google.protobuf.FieldDescriptorProto
static constexpr uint32_t FDP_FIELD_name    = 1;  // string
static constexpr uint32_t FDP_FIELD_number  = 3;  // int32 (proto field tag)
static constexpr uint32_t FDP_FIELD_type    = 5;  // FieldDescriptorProto.Type enum
static constexpr uint32_t FDP_FIELD_type_name = 6; // string (for MESSAGE type)

// google.protobuf.MessageOptions extension: proto_automations.msg_id = 52000
static constexpr uint32_t MSG_ID_EXTENSION_FIELD = 52000;

// google.protobuf.FieldDescriptorProto.Type enum values
static constexpr int FDP_TYPE_DOUBLE  = 1;
static constexpr int FDP_TYPE_FLOAT   = 2;
static constexpr int FDP_TYPE_INT64   = 3;
static constexpr int FDP_TYPE_UINT64  = 4;
static constexpr int FDP_TYPE_INT32   = 5;
static constexpr int FDP_TYPE_FIXED64 = 6;
static constexpr int FDP_TYPE_FIXED32 = 7;
static constexpr int FDP_TYPE_BOOL    = 8;
static constexpr int FDP_TYPE_STRING  = 9;
static constexpr int FDP_TYPE_MESSAGE = 11;
static constexpr int FDP_TYPE_BYTES   = 12;
static constexpr int FDP_TYPE_UINT32  = 13;

// ── Helpers ───────────────────────────────────────────────────────────────────

static bool read_string(pb_istream_t& stream, std::string& out) {
    uint64_t len;
    if (!pb_decode_varint(&stream, &len)) return false;
    out.resize(static_cast<size_t>(len));
    if (len == 0) return true;
    return pb_read(&stream, reinterpret_cast<pb_byte_t*>(&out[0]), static_cast<size_t>(len));
}

static bool skip_field(pb_istream_t& stream, pb_wire_type_t wt) {
    return pb_skip_field(&stream, wt);
}

// Convert FieldDescriptorProto.Type to our kind string.
static std::string fdp_type_to_kind(int type) {
    switch (type) {
        case FDP_TYPE_BOOL:    return "bool";
        case FDP_TYPE_INT64:   return "int64";
        case FDP_TYPE_INT32:   return "int64";   // int32 is compatible
        case FDP_TYPE_FIXED32: return "uint64";
        case FDP_TYPE_FIXED64: return "uint64";
        case FDP_TYPE_UINT64:  return "uint64";
        case FDP_TYPE_UINT32:  return "uint64";  // uint32 is compatible
        case FDP_TYPE_DOUBLE:  return "double";
        case FDP_TYPE_FLOAT:   return "double";  // float maps to double
        case FDP_TYPE_STRING:  return "string";
        case FDP_TYPE_BYTES:   return "bytes";
        case FDP_TYPE_MESSAGE: return "message";
        default:               return "int64";
    }
}

// ── MessageOptions parser ─────────────────────────────────────────────────────

// Returns the msg_id from extension field 52000, or 0 if not present.
static int32_t parse_message_options(pb_istream_t stream) {
    uint32_t tag;
    pb_wire_type_t wt;
    bool eof;
    while (pb_decode_tag(&stream, &wt, &tag, &eof) && !eof) {
        if (tag == MSG_ID_EXTENSION_FIELD && wt == PB_WT_VARINT) {
            uint64_t v;
            if (pb_decode_varint(&stream, &v)) {
                return static_cast<int32_t>(v);
            }
        } else {
            if (!skip_field(stream, wt)) break;
        }
    }
    return 0;
}

// ── FieldDescriptorProto parser ───────────────────────────────────────────────

static FieldInfo parse_field_descriptor(pb_istream_t stream) {
    FieldInfo fi;
    uint32_t tag;
    pb_wire_type_t wt;
    bool eof;
    int field_type = 0;

    while (pb_decode_tag(&stream, &wt, &tag, &eof) && !eof) {
        if (tag == FDP_FIELD_name && wt == PB_WT_STRING) {
            read_string(stream, fi.name);
        } else if (tag == FDP_FIELD_number && wt == PB_WT_VARINT) {
            uint64_t v;
            pb_decode_varint(&stream, &v);
            fi.tag = static_cast<uint32_t>(v);
        } else if (tag == FDP_FIELD_type && wt == PB_WT_VARINT) {
            uint64_t v;
            pb_decode_varint(&stream, &v);
            field_type = static_cast<int>(v);
        } else if (tag == FDP_FIELD_type_name && wt == PB_WT_STRING) {
            // We only need the kind to decide if it's "message"; discard the full name
            read_string(stream, fi.nested_msg_name);
        } else {
            skip_field(stream, wt);
        }
    }
    fi.kind = fdp_type_to_kind(field_type);
    return fi;
}

// ── DescriptorProto parser (recursive for nested types) ──────────────────────

static void parse_descriptor_proto(pb_istream_t stream,
                                   const std::string& package,
                                   const std::string& parent_prefix,
                                   std::vector<MessageInfo>& out) {
    MessageInfo mi;
    std::string local_name;
    int32_t msg_id = 0;

    // First pass: collect name + fields + options, and record nested type substreams
    struct SubstreamRecord { pb_istream_t stream; };
    std::vector<SubstreamRecord> nested_substreams;

    // We decode in one pass but store substream snapshots for nested types.
    // Because the stream is consumed linearly, we decode everything now.
    uint32_t tag;
    pb_wire_type_t wt;
    bool eof;

    while (pb_decode_tag(&stream, &wt, &tag, &eof) && !eof) {
        if (tag == DP_name && wt == PB_WT_STRING) {
            read_string(stream, local_name);
        } else if (tag == DP_field && wt == PB_WT_STRING) {
            pb_istream_t sub;
            if (!pb_make_string_substream(&stream, &sub)) continue;
            mi.fields.push_back(parse_field_descriptor(sub));
            pb_close_string_substream(&stream, &sub);
        } else if (tag == DP_nested_type && wt == PB_WT_STRING) {
            pb_istream_t sub;
            if (!pb_make_string_substream(&stream, &sub)) continue;
            // defer: need local_name to build full_prefix
            nested_substreams.push_back({sub});
            pb_close_string_substream(&stream, &sub);
        } else if (tag == DP_options && wt == PB_WT_STRING) {
            pb_istream_t sub;
            if (!pb_make_string_substream(&stream, &sub)) continue;
            msg_id = parse_message_options(sub);
            pb_close_string_substream(&stream, &sub);
        } else {
            skip_field(stream, wt);
        }
    }

    // Build names
    std::string full_prefix = parent_prefix.empty() ? local_name : (parent_prefix + "." + local_name);
    mi.local_name = local_name;
    mi.full_name  = package.empty() ? full_prefix : (package + "." + full_prefix);
    mi.msg_id     = msg_id;
    out.push_back(std::move(mi));

    // Recurse into nested types — but now the substreams are already consumed above
    // We need to re-decode. Let me restructure: store nested bytes explicitly.
    // The above approach has a bug: the nested_substreams are created but pb_close already happened.
    // The streams stored are snapshot copies though — pb_istream_t is a value type in nanopb.
    for (auto& rec : nested_substreams) {
        parse_descriptor_proto(rec.stream, package, full_prefix, out);
    }
}

// ── FileDescriptorProto parser ────────────────────────────────────────────────

static void parse_file_descriptor(pb_istream_t stream, std::vector<MessageInfo>& out) {
    std::string package;

    // Two-pass: first decode package + name, then message_types
    // Actually, fields can appear in any order. We buffer nested streams.
    struct MsgSubstream { pb_istream_t s; };
    std::vector<MsgSubstream> msg_substreams;

    uint32_t tag;
    pb_wire_type_t wt;
    bool eof;

    while (pb_decode_tag(&stream, &wt, &tag, &eof) && !eof) {
        if (tag == FDP_package && wt == PB_WT_STRING) {
            read_string(stream, package);
        } else if (tag == FDP_name && wt == PB_WT_STRING) {
            // file name — not used
            std::string tmp;
            read_string(stream, tmp);
        } else if (tag == FDP_message_type && wt == PB_WT_STRING) {
            pb_istream_t sub;
            if (!pb_make_string_substream(&stream, &sub)) continue;
            msg_substreams.push_back({sub});
            pb_close_string_substream(&stream, &sub);
        } else {
            skip_field(stream, wt);
        }
    }

    for (auto& ms : msg_substreams) {
        parse_descriptor_proto(ms.s, package, "", out);
    }
}

// ── FileDescriptorSet parser ──────────────────────────────────────────────────

static std::vector<MessageInfo> parse_file_descriptor_set(const uint8_t* data, size_t len) {
    pb_istream_t stream = pb_istream_from_buffer(data, len);
    std::vector<MessageInfo> result;

    uint32_t tag;
    pb_wire_type_t wt;
    bool eof;

    while (pb_decode_tag(&stream, &wt, &tag, &eof) && !eof) {
        if (tag == FDS_file && wt == PB_WT_STRING) {
            pb_istream_t sub;
            if (!pb_make_string_substream(&stream, &sub)) continue;
            parse_file_descriptor(sub, result);
            pb_close_string_substream(&stream, &sub);
        } else {
            if (!skip_field(stream, wt)) break;
        }
    }
    return result;
}

// ── DescriptorBundle ──────────────────────────────────────────────────────────

DescriptorBundle DescriptorBundle::from_bytes(const uint8_t* data, size_t len) {
    if (!data || len == 0) {
        throw CompileError("DescriptorBundle: empty bytes");
    }

    std::vector<MessageInfo> msgs = parse_file_descriptor_set(data, len);

    if (msgs.empty()) {
        // Verify the bytes look like valid protobuf by checking the first tag/wire-type pair.
        // Valid wire types are 0–5; type 6 and 7 are reserved/invalid.
        pb_istream_t test = pb_istream_from_buffer(data, len);
        uint32_t tag; pb_wire_type_t wt; bool eof;
        if (!pb_decode_tag(&test, &wt, &tag, &eof)) {
            throw CompileError("DescriptorBundle: malformed descriptor bytes");
        }
        // wire type 6 and 7 are not valid in any protobuf version
        if (!eof && (wt > 5)) {
            throw CompileError("DescriptorBundle: malformed descriptor bytes");
        }
        // Check that skip_field succeeds for the first field — catches partial/truncated data
        if (!eof && !pb_skip_field(&test, wt)) {
            throw CompileError("DescriptorBundle: malformed descriptor bytes");
        }
        // Valid protobuf but no messages — that's OK (empty or proto-only files)
    }

    DescriptorBundle bundle;

    for (auto& mi : msgs) {
        // Check for duplicate msg_id (non-zero only)
        if (mi.msg_id != 0) {
            for (auto& [name, existing] : bundle.messages) {
                if (existing.msg_id == mi.msg_id) {
                    throw CompileError(
                        "DescriptorBundle: duplicate msg_id " + std::to_string(mi.msg_id) +
                        " on messages '" + existing.full_name + "' and '" + mi.full_name + "'");
                }
            }
        }
        // Index by local name (first occurrence wins for duplicates across files)
        if (bundle.messages.find(mi.local_name) == bundle.messages.end()) {
            bundle.messages[mi.local_name] = mi;
        }
        // Also index by full_name if different
        if (mi.full_name != mi.local_name &&
            bundle.messages.find(mi.full_name) == bundle.messages.end()) {
            bundle.messages[mi.full_name] = mi;
        }
        // Build global_field_tags
        for (auto& f : mi.fields) {
            if (!f.name.empty() && bundle.global_field_tags.find(f.name) == bundle.global_field_tags.end()) {
                bundle.global_field_tags[f.name] = f.tag;
            }
        }
    }
    return bundle;
}

const MessageInfo* DescriptorBundle::find_message(const std::string& name) const {
    auto it = messages.find(name);
    if (it != messages.end()) return &it->second;
    return nullptr;
}

const MessageInfo& DescriptorBundle::require_message(const std::string& name) const {
    const MessageInfo* mi = find_message(name);
    if (!mi) {
        throw CompileError("message '" + name + "' not found in descriptor bundle");
    }
    if (mi->msg_id == 0) {
        throw CompileError(
            "message '" + name + "' has no (proto_automations.msg_id) annotation");
    }
    return *mi;
}

const FieldInfo* DescriptorBundle::find_field(const MessageInfo& msg,
                                               const std::string& field_name) const {
    for (auto& f : msg.fields) {
        if (f.name == field_name) return &f;
    }
    return nullptr;
}

} // namespace proto_automations::compiler
