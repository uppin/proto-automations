#include "proto_automations/engine.hpp"
#include "proto_automations/held_value.hpp"

namespace proto_automations {

Engine::Engine() = default;

std::uint64_t Engine::now_ms() const {
    if (clock_)
        return clock_->now_ms();
    return 0;
}

Engine::LoadResult Engine::load_spec(const std::string& name, const std::uint8_t* data,
                                                std::size_t len, std::string& err) {
    auto candidate = std::make_unique<LoadedSpec>();
    if (!candidate->decode_from(data, len, err))
        return LoadResult::kDecodeFailed;
    if (!candidate->validate(err))
        return LoadResult::kValidateFailed;

    auto it = slots_.find(name);
    if (it != slots_.end()) {
        teardown_derived_values(it->second);
        it->second.spec = std::move(candidate);
        it->second.expr.reset(it->second.spec->spec.expr_nodes_count);
        it->second.triggers.reset(it->second.spec->spec.triggers_count);
        it->second.paused = false;
        setup_derived_values(it->second);
    } else {
        Slot slot;
        slot.spec = std::move(candidate);
        slot.expr.reset(slot.spec->spec.expr_nodes_count);
        slot.triggers.reset(slot.spec->spec.triggers_count);
        setup_derived_values(slot);
        slots_.emplace(name, std::move(slot));
    }
    return LoadResult::kOk;
}

bool Engine::unload(const std::string& name) {
    auto it = slots_.find(name);
    if (it == slots_.end())
        return false;
    teardown_derived_values(it->second);
    slots_.erase(it);
    return true;
}

bool Engine::pause(const std::string& name) {
    auto it = slots_.find(name);
    if (it == slots_.end())
        return false;
    it->second.paused = true;
    return true;
}

bool Engine::resume(const std::string& name) {
    auto it = slots_.find(name);
    if (it == slots_.end())
        return false;
    it->second.paused = false;
    return true;
}

void Engine::on_message(std::uint32_t msg_id, const std::uint8_t* payload, std::size_t len) {
    if (slots_.empty())
        return;

    std::string err;
    Value decoded;
    bool decoded_ok = false;

    for (auto& [name, slot] : slots_) {
        if (slot.paused)
            continue;
        if (slot.decoder.decode_root(slot.spec->table, msg_id, payload, len, decoded, err)) {
            decoded_ok = true;
            break;
        }
    }

    if (decoded_ok)
        state_.merge_message(std::move(decoded));

    run_triggers();
}

void Engine::tick() {
    const std::uint64_t t = now_ms();
    for (auto& [name, slot] : slots_) {
        if (slot.paused)
            continue;
        for (auto& dv : slot.derived_values)
            dv->tick(t);
    }
    run_triggers();
}

void Engine::set_value(const std::vector<std::uint32_t>& path, Value val) {
    if (is_derived_output(path))
        return;
    state_.set_at_path(path, std::move(val));
    run_triggers();
}

void Engine::set_values(std::vector<std::pair<std::vector<std::uint32_t>, Value>> assignments) {
    for (auto& [path, val] : assignments) {
        if (!is_derived_output(path))
            state_.set_at_path(path, std::move(val));
    }
    run_triggers();
}

Engine::WatchId Engine::watch(const std::vector<std::uint32_t>& path, StateTree::WatchFn fn) {
    return state_.watch(path, std::move(fn));
}

bool Engine::unwatch(WatchId id) {
    return state_.unwatch(id);
}

bool Engine::has_automation(const std::string& name) const {
    return slots_.count(name) > 0;
}

std::vector<std::string> Engine::automation_names() const {
    std::vector<std::string> names;
    names.reserve(slots_.size());
    for (const auto& [name, slot] : slots_)
        names.push_back(name);
    return names;
}

bool Engine::is_paused(const std::string& name) const {
    auto it = slots_.find(name);
    if (it == slots_.end())
        return false;
    return it->second.paused;
}

const LoadedSpec* Engine::active_spec(const std::string& name) const {
    auto it = slots_.find(name);
    if (it == slots_.end())
        return nullptr;
    return it->second.spec.get();
}

void Engine::run_triggers() {
    if (slots_.empty())
        return;
    std::string err;
    const std::uint64_t t = now_ms();
    for (auto& [name, slot] : slots_) {
        if (slot.paused)
            continue;
        slot.triggers.dispatch(*slot.spec, slot.expr, state_, t, handlers_, emit_, slot.encoder,
                               err);
    }
}

void Engine::setup_derived_values(Slot& slot) {
    const auto& spec = slot.spec->spec;
    for (pb_size_t i = 0; i < spec.held_values_count; ++i) {
        const auto& hv = spec.held_values[i];
        std::vector<std::uint32_t> src(hv.source_path, hv.source_path + hv.source_path_count);
        std::vector<std::uint32_t> out(hv.output_path, hv.output_path + hv.output_path_count);

        auto runner = std::make_unique<HeldValueRunner>(
            state_, *clock_, std::move(src), std::move(out), hv.hold_ms);

        DerivedValue* ptr = runner.get();
        for (const auto& sp : ptr->source_paths()) {
            auto wid = state_.watch(sp, [ptr, &slot](const Value*, const Value&) {
                if (!slot.paused)
                    ptr->on_source_changed();
            });
            slot.derived_watch_ids.push_back(wid);
        }

        slot.derived_values.push_back(std::move(runner));
    }
}

void Engine::teardown_derived_values(Slot& slot) {
    for (auto wid : slot.derived_watch_ids)
        state_.unwatch(wid);
    slot.derived_watch_ids.clear();
    slot.derived_values.clear();
}

bool Engine::is_derived_output(const std::vector<std::uint32_t>& path) const {
    for (const auto& [name, slot] : slots_) {
        for (const auto& dv : slot.derived_values) {
            if (dv->output_path() == path)
                return true;
        }
    }
    return false;
}

} // namespace proto_automations
