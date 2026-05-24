#pragma once

#include "automation_spec.pb.h"
#include "proto_automations/decoder.hpp"
#include "proto_automations/value.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace proto_automations {

struct LoadedSpec {
    proto_automations_AutomationSpec spec{};
    DecoderTable table;
    std::unordered_map<std::string, std::uint32_t> named_roots;

    LoadedSpec() = default;
    ~LoadedSpec();
    LoadedSpec(LoadedSpec&& o) noexcept;
    LoadedSpec& operator=(LoadedSpec&& o) noexcept;
    LoadedSpec(const LoadedSpec&) = delete;
    LoadedSpec& operator=(const LoadedSpec&) = delete;

    bool decode_from(const std::uint8_t* data, std::size_t len, std::string& err);

    /** Shallow bind to a static/runtime tree; no pb_decode and no pb_release on destroy. */
    bool adopt_static_tree(const proto_automations_AutomationSpec& src, std::string& err);

    bool validate(std::string& err) const;
    void rebuild_named_map();
    void rebuild_decoder_table();

    bool spec_owns_pb_heap_ = false;
};

Value value_from_scalar_pb(const proto_automations_ScalarConst& c);

} // namespace proto_automations
