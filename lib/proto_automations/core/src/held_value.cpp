#include "proto_automations/held_value.hpp"

namespace proto_automations {

HeldValueRunner::HeldValueRunner(StateTree& tree, IClock& clock,
                                 std::vector<std::uint32_t> source_path,
                                 std::vector<std::uint32_t> output_path,
                                 std::uint64_t hold_ms)
    : tree_(tree), clock_(clock), output_path_(std::move(output_path)),
      hold_ms_(hold_ms) {
    source_paths_.push_back(std::move(source_path));
}

void HeldValueRunner::on_source_changed() {
    sync_from_source(clock_.now_ms());
}

void HeldValueRunner::tick(std::uint64_t now_ms) {
    sync_from_source(now_ms);
}

const std::vector<std::vector<std::uint32_t>>& HeldValueRunner::source_paths() const {
    return source_paths_;
}

const std::vector<std::uint32_t>& HeldValueRunner::output_path() const {
    return output_path_;
}

void HeldValueRunner::sync_from_source(std::uint64_t now_ms) {
    const bool cur_b = read_source_b();
    if (cur_b) {
        if (!in_b_) {
            in_b_ = true;
            entered_b_ms_ = now_ms;
        } else if (!output_ && now_ms - entered_b_ms_ >= hold_ms_) {
            publish_output(true);
        }
        return;
    }
    if (in_b_ || output_) {
        in_b_ = false;
        publish_output(false);
    }
}

void HeldValueRunner::publish_output(bool out) {
    if (published_ && output_ == out)
        return;
    output_ = out;
    published_ = true;
    tree_.set_at_path(output_path_, Value::Bool(out));
}

bool HeldValueRunner::read_source_b() const {
    const Value* v = tree_.get_at_path(source_paths_[0]);
    if (!v)
        return false;
    return v->as_bool();
}

} // namespace proto_automations
