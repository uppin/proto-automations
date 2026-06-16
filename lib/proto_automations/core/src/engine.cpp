#include "proto_automations/engine.hpp"
#include "proto_automations/debug.hpp"
#include "proto_automations/held_value.hpp"

#include <type_traits>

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
        halt_trees(it->second);
        teardown_derived_values(it->second);
        it->second.spec = std::move(candidate);
        it->second.expr.reset(it->second.spec->spec.expr_nodes_count);
        it->second.triggers.reset(it->second.spec->spec.triggers_count);
        it->second.paused = false;
        setup_derived_values(it->second);
        setup_trees(it->second);
        auto_metrics_[name].reset();
        prev_synced_auto_[name].reset();
    } else {
        Slot slot;
        slot.spec = std::move(candidate);
        slot.expr.reset(slot.spec->spec.expr_nodes_count);
        slot.triggers.reset(slot.spec->spec.triggers_count);
        auto [ins, _] = slots_.emplace(name, std::move(slot));
        setup_derived_values(ins->second);
        setup_trees(ins->second);
        auto_metrics_[name] = Metrics{};
        prev_synced_auto_[name] = Metrics{};
    }
    ++global_metrics_.spec_loads;
    return LoadResult::kOk;
}

Engine::LoadResult Engine::load_spec_from_tree(const std::string& name,
                                               const proto_automations_AutomationSpec& tree,
                                               std::string& err) {
    auto candidate = std::make_unique<LoadedSpec>();
    if (!candidate->adopt_static_tree(tree, err))
        return LoadResult::kValidateFailed;

    auto it = slots_.find(name);
    if (it != slots_.end()) {
        halt_trees(it->second);
        it->second.spec = std::move(candidate);
        it->second.expr.reset(it->second.spec->spec.expr_nodes_count);
        it->second.triggers.reset(it->second.spec->spec.triggers_count);
        it->second.paused = false;
        setup_trees(it->second);
    } else {
        Slot slot;
        slot.spec = std::move(candidate);
        slot.expr.reset(slot.spec->spec.expr_nodes_count);
        slot.triggers.reset(slot.spec->spec.triggers_count);
        auto [ins, _] = slots_.emplace(name, std::move(slot));
        setup_trees(ins->second);
    }
    return LoadResult::kOk;
}

bool Engine::unload(const std::string& name) {
    auto it = slots_.find(name);
    if (it == slots_.end())
        return false;
    halt_trees(it->second);
    teardown_derived_values(it->second);
    slots_.erase(it);
    auto_metrics_.erase(name);
    prev_synced_auto_.erase(name);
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
    PA_DEBUG_PRINT("enqueue MessageTask msg_id=%u len=%zu", msg_id, len);
    queue_->enqueue(MessageTask{msg_id, {payload, payload + len}});
    drain();
}

void Engine::tick() {
    queue_->enqueue(TickTask{});
    drain();
}

void Engine::set_value(const std::vector<std::uint32_t>& path, Value val) {
    queue_->enqueue(SetValueTask{path, std::move(val)});
    drain();
}

void Engine::set_values(std::vector<std::pair<std::vector<std::uint32_t>, Value>> assignments) {
    queue_->enqueue(SetValuesTask{std::move(assignments)});
    drain();
}

void Engine::drain() {
    if (draining_)
        return;
    draining_ = true;
    PA_DEBUG_PRINT("drain: start");
    while (!queue_->empty()) {
        Task task = queue_->dequeue();
        std::visit([this](auto&& t) {
            using T = std::decay_t<decltype(t)>;
            if constexpr (std::is_same_v<T, MessageTask>)
                process_message(t);
            else if constexpr (std::is_same_v<T, SetValueTask>)
                process_set_value(t);
            else if constexpr (std::is_same_v<T, SetValuesTask>)
                process_set_values(t);
            else if constexpr (std::is_same_v<T, TickTask>)
                process_tick();
        }, task);
    }
    PA_DEBUG_PRINT("drain: complete");
    draining_ = false;
}

void Engine::process_message(MessageTask& task) {
    sync_metrics();
    ++global_metrics_.messages_received;

    if (slots_.empty()) {
        sync_metrics();
        return;
    }

    std::string err;
    Value decoded;
    bool decoded_ok = false;

    for (auto& [name, slot] : slots_) {
        if (slot.paused)
            continue;
        if (slot.decoder.decode_root(slot.spec->table, task.msg_id, task.payload.data(),
                                      task.payload.size(), decoded, err)) {
            decoded_ok = true;
            ++global_metrics_.messages_decoded;
            auto_metrics_[name].messages_decoded++;
            break;
        }
    }

    if (decoded_ok) {
        state_.merge_message(std::move(decoded));
        ++global_metrics_.state_changes;
    }

    run_triggers();
    sync_metrics();
}

void Engine::process_set_value(SetValueTask& task) {
    sync_metrics();
    if (is_derived_output(task.path))
        return;
    state_.set_at_path(task.path, std::move(task.val));
    ++global_metrics_.state_changes;
    run_triggers();
    sync_metrics();
}

void Engine::process_set_values(SetValuesTask& task) {
    sync_metrics();
    for (auto& [path, val] : task.assignments) {
        if (!is_derived_output(path)) {
            state_.set_at_path(path, std::move(val));
            ++global_metrics_.state_changes;
        }
    }
    run_triggers();
    sync_metrics();
}

void Engine::process_tick() {
    sync_metrics();
    ++global_metrics_.ticks;
    const std::uint64_t t = now_ms();
    for (auto& [name, slot] : slots_) {
        if (slot.paused)
            continue;
        for (auto& dv : slot.derived_values)
            dv->tick(t);
    }
    for (auto& [name, slot] : slots_) {
        if (slot.paused || slot.trees.empty())
            continue;
        BtContext ctx = make_bt_context(slot, t);
        for (auto& tree : slot.trees)
            tree->tick(ctx);
    }
    run_triggers();
    sync_metrics();
}

Engine::WatchId Engine::watch(const std::vector<std::uint32_t>& path, StateTree::WatchFn fn) {
    return state_.watch(path, [this, fn = std::move(fn)](const Value* old_v, const Value& new_v) {
        ++global_metrics_.watch_notifications;
        fn(old_v, new_v);
    });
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

const Metrics* Engine::automation_metrics(const std::string& name) const {
    auto it = auto_metrics_.find(name);
    if (it == auto_metrics_.end())
        return nullptr;
    return &it->second;
}

void Engine::reset_metrics() {
    global_metrics_.reset();
    for (auto& [name, m] : auto_metrics_)
        m.reset();

    auto write_zeros = [this](const std::vector<std::uint32_t>& base) {
        for (std::uint32_t tag = metrics_tags::kMessagesReceived;
             tag <= metrics_tags::kSpecLoads; ++tag) {
            auto path = base;
            path.push_back(tag);
            state_.set_at_path(path, Value::Uint64(0));
        }
    };
    write_zeros({metrics_tags::kRoot, metrics_tags::kGlobal});
    for (const auto& [name, _] : auto_metrics_) {
        std::uint32_t tag = automation_metrics_tag(name);
        write_zeros({metrics_tags::kRoot, metrics_tags::kPerAuto, tag});
    }

    prev_synced_global_.reset();
    for (auto& [name, m] : prev_synced_auto_)
        m.reset();
}

void Engine::reset_metrics(const std::string& name) {
    auto it = auto_metrics_.find(name);
    if (it != auto_metrics_.end())
        it->second.reset();
    auto pit = prev_synced_auto_.find(name);
    if (pit != prev_synced_auto_.end())
        pit->second.reset();
}

std::uint32_t Engine::automation_metrics_tag(const std::string& name) {
    std::uint32_t h = 2166136261u;
    for (char c : name) {
        h ^= static_cast<std::uint32_t>(static_cast<unsigned char>(c));
        h *= 16777619u;
    }
    return h;
}

void Engine::sync_one(StateTree& state, const Metrics& cur, Metrics& prev,
                      const std::vector<std::uint32_t>& base) {
    auto write = [&](std::uint32_t tag, std::uint64_t cur_val, std::uint64_t& prev_val) {
        if (cur_val != prev_val) {
            auto path = base;
            path.push_back(tag);
            state.set_at_path(path, Value::Uint64(cur_val));
            prev_val = cur_val;
        }
    };
    write(metrics_tags::kMessagesReceived, cur.messages_received, prev.messages_received);
    write(metrics_tags::kMessagesDecoded, cur.messages_decoded, prev.messages_decoded);
    write(metrics_tags::kStateChanges, cur.state_changes, prev.state_changes);
    write(metrics_tags::kTriggersFired, cur.triggers_fired, prev.triggers_fired);
    write(metrics_tags::kTriggerEvaluations, cur.trigger_evaluations, prev.trigger_evaluations);
    write(metrics_tags::kActionsExecuted, cur.actions_executed, prev.actions_executed);
    write(metrics_tags::kCallHandlerCount, cur.call_handler_count, prev.call_handler_count);
    write(metrics_tags::kEmitMessageCount, cur.emit_message_count, prev.emit_message_count);
    write(metrics_tags::kSetStateCount, cur.set_state_count, prev.set_state_count);
    write(metrics_tags::kTicks, cur.ticks, prev.ticks);
    write(metrics_tags::kWatchNotifications, cur.watch_notifications, prev.watch_notifications);
    write(metrics_tags::kSpecLoads, cur.spec_loads, prev.spec_loads);
}

void Engine::sync_metrics() {
    sync_one(state_, global_metrics_, prev_synced_global_,
             {metrics_tags::kRoot, metrics_tags::kGlobal});
    for (auto& [name, m] : auto_metrics_) {
        std::uint32_t tag = automation_metrics_tag(name);
        sync_one(state_, m, prev_synced_auto_[name],
                 {metrics_tags::kRoot, metrics_tags::kPerAuto, tag});
    }
}

void Engine::run_triggers() {
    if (slots_.empty())
        return;
    std::string err;
    const std::uint64_t t = now_ms();
    for (auto& [name, slot] : slots_) {
        if (slot.paused)
            continue;
        Metrics* am = nullptr;
        auto ait = auto_metrics_.find(name);
        if (ait != auto_metrics_.end())
            am = &ait->second;
        slot.triggers.dispatch(*slot.spec, slot.expr, state_, t, handlers_, emit_, slot.encoder,
                               err, &global_metrics_, am);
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

BtContext Engine::make_bt_context(Slot& slot, std::uint64_t now_ms) {
    BtContext ctx;
    ctx.state = &state_;
    ctx.spec = slot.spec.get();
    ctx.expr = &slot.expr;
    ctx.actions = actions_;
    ctx.now_ms = now_ms;
    return ctx;
}

void Engine::setup_trees(Slot& slot) {
    slot.trees.clear();
    const auto& spec = slot.spec->spec;
    for (pb_size_t i = 0; i < spec.behavior_trees_count; ++i) {
        std::string err;
        auto tree = build_tree(spec.behavior_trees[i], err);
        if (tree)
            slot.trees.push_back(std::move(tree));
    }
}

void Engine::halt_trees(Slot& slot) {
    if (slot.trees.empty())
        return;
    BtContext ctx = make_bt_context(slot, now_ms());
    for (auto& tree : slot.trees)
        tree->halt(ctx);
    slot.trees.clear();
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
