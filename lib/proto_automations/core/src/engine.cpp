#include "proto_automations/engine.hpp"

namespace proto_automations {

Engine::Engine() = default;

std::uint64_t Engine::now_ms() const {
    if (clock_)
        return clock_->now_ms();
    return 0;
}

Engine::LoadResult Engine::load_spec(const std::uint8_t* data, std::size_t len, std::string& err) {
    auto candidate = std::make_unique<LoadedSpec>();
    if (!candidate->decode_from(data, len, err))
        return LoadResult::kDecodeFailed;
    if (!candidate->validate(err))
        return LoadResult::kValidateFailed;

    spec_ = std::move(candidate);
    state_.reset_empty_root();
    expr_.reset(spec_->spec.expr_nodes_count);
    triggers_.reset(spec_->spec.triggers_count);
    return LoadResult::kOk;
}

void Engine::on_message(std::uint32_t msg_id, const std::uint8_t* payload, std::size_t len) {
    if (!spec_)
        return;
    std::string err;
    Value decoded;
    if (!decoder_.decode_root(spec_->table, msg_id, payload, len, decoded, err))
        return;
    state_.replace_root_message(std::move(decoded));
    run_triggers();
}

void Engine::tick() {
    run_triggers();
}

void Engine::run_triggers() {
    if (!spec_)
        return;
    std::string err;
    triggers_.dispatch(*spec_, expr_, state_, now_ms(), handlers_, emit_, encoder_, err);
}

} // namespace proto_automations
