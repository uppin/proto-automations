#pragma once

#include "proto_automations/derived_value.hpp"
#include "proto_automations/ports.hpp"
#include "proto_automations/state_tree.hpp"

#include <cstdint>
#include <vector>

namespace proto_automations {

class HeldValueRunner : public DerivedValue {
public:
    HeldValueRunner(StateTree& tree, IClock& clock,
                    std::vector<std::uint32_t> source_path,
                    std::vector<std::uint32_t> output_path,
                    std::uint64_t hold_ms);

    void on_source_changed() override;
    void tick(std::uint64_t now_ms) override;

    const std::vector<std::vector<std::uint32_t>>& source_paths() const override;
    const std::vector<std::uint32_t>& output_path() const override;

    bool output() const { return output_; }

private:
    void sync_from_source(std::uint64_t now_ms);
    void publish_output(bool out);
    bool read_source_b() const;

    StateTree& tree_;
    IClock& clock_;
    std::vector<std::vector<std::uint32_t>> source_paths_;
    std::vector<std::uint32_t> output_path_;
    std::uint64_t hold_ms_;

    bool in_b_ = false;
    bool output_ = false;
    bool published_ = false;
    std::uint64_t entered_b_ms_ = 0;
};

} // namespace proto_automations
