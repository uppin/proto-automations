#pragma once

#include <cstdint>
#include <vector>

namespace proto_automations {

class DerivedValue {
public:
    virtual ~DerivedValue() = default;

    virtual void on_source_changed() = 0;
    virtual void tick(std::uint64_t now_ms) = 0;

    virtual const std::vector<std::vector<std::uint32_t>>& source_paths() const = 0;
    virtual const std::vector<std::uint32_t>& output_path() const = 0;
};

} // namespace proto_automations
