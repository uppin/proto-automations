#pragma once

#include "proto_automations/action_runtime.hpp"
#include "proto_automations/behavior_tree.hpp"
#include "proto_automations/decoder.hpp"
#include "proto_automations/derived_value.hpp"
#include "proto_automations/encoder.hpp"
#include "proto_automations/evaluator.hpp"
#include "proto_automations/loaded_spec.hpp"
#include "proto_automations/metrics.hpp"
#include "proto_automations/ports.hpp"
#include "proto_automations/state_tree.hpp"
#include "proto_automations/task_queue.hpp"
#include "proto_automations/trigger_dispatcher.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace proto_automations {

class Engine {
public:
    enum class LoadResult {
        kOk,
        kDecodeFailed,
        kValidateFailed,
    };

    Engine();

    void set_clock(IClock* clock) { clock_ = clock; }
    void set_handlers(IHandlerRegistry* h) { handlers_ = h; }
    void set_emit_sink(IEmitSink* e) { emit_ = e; }
    void set_action_runtime(IActionRuntime* r) { actions_ = r; }
    void set_task_queue(ITaskQueue* q) { queue_ = q ? q : &default_queue_; }

    LoadResult load_spec(const std::string& name, const std::uint8_t* data, std::size_t len,
                         std::string& err);
    LoadResult load_spec_from_tree(const std::string& name,
                                   const proto_automations_AutomationSpec& tree,
                                   std::string& err);
    bool unload(const std::string& name);
    bool pause(const std::string& name);
    bool resume(const std::string& name);

    void on_message(std::uint32_t msg_id, const std::uint8_t* payload, std::size_t len);
    void tick();

    using WatchId = StateTree::WatchId;

    void set_value(const std::vector<std::uint32_t>& path, Value val);
    void set_values(std::vector<std::pair<std::vector<std::uint32_t>, Value>> assignments);

    WatchId watch(const std::vector<std::uint32_t>& path, StateTree::WatchFn fn);
    bool unwatch(WatchId id);

    bool has_automation(const std::string& name) const;
    std::vector<std::string> automation_names() const;
    bool is_paused(const std::string& name) const;
    const LoadedSpec* active_spec(const std::string& name) const;

    StateTree& state() { return state_; }
    const StateTree& state() const { return state_; }

    const Metrics& metrics() const { return global_metrics_; }
    const Metrics* automation_metrics(const std::string& name) const;
    void reset_metrics();
    void reset_metrics(const std::string& name);
    static std::uint32_t automation_metrics_tag(const std::string& name);

private:
    struct Slot {
        std::unique_ptr<LoadedSpec> spec;
        Decoder decoder;
        Encoder encoder;
        ExprEvaluator expr;
        TriggerDispatcher triggers;
        std::vector<std::unique_ptr<DerivedValue>> derived_values;
        std::vector<WatchId> derived_watch_ids;
        std::vector<std::unique_ptr<BehaviorTreeRunner>> trees;
        bool paused = false;
    };

    void setup_derived_values(Slot& slot);
    void teardown_derived_values(Slot& slot);
    bool is_derived_output(const std::vector<std::uint32_t>& path) const;

    void setup_trees(Slot& slot);
    void halt_trees(Slot& slot);
    BtContext make_bt_context(Slot& slot, std::uint64_t now_ms);

    void drain();
    void process_message(MessageTask& task);
    void process_set_value(SetValueTask& task);
    void process_set_values(SetValuesTask& task);
    void process_tick();

    std::map<std::string, Slot> slots_;
    StateTree state_;

    InMemoryTaskQueue default_queue_;
    ITaskQueue* queue_ = &default_queue_;
    bool draining_ = false;

    IClock* clock_ = nullptr;
    IHandlerRegistry* handlers_ = nullptr;
    IEmitSink* emit_ = nullptr;
    IActionRuntime* actions_ = nullptr;

    Metrics global_metrics_;
    std::map<std::string, Metrics> auto_metrics_;
    Metrics prev_synced_global_;
    std::map<std::string, Metrics> prev_synced_auto_;

    std::uint64_t now_ms() const;
    void run_triggers();
    void sync_metrics();
    static void sync_one(StateTree& state, const Metrics& cur, Metrics& prev,
                         const std::vector<std::uint32_t>& base);
};

} // namespace proto_automations
