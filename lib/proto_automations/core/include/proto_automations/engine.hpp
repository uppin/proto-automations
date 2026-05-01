#pragma once

#include "proto_automations/decoder.hpp"
#include "proto_automations/encoder.hpp"
#include "proto_automations/evaluator.hpp"
#include "proto_automations/loaded_spec.hpp"
#include "proto_automations/ports.hpp"
#include "proto_automations/state_tree.hpp"
#include "proto_automations/trigger_dispatcher.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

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

    /** Replace active automation; on failure the previous spec is kept. */
    LoadResult load_spec(const std::uint8_t* data, std::size_t len, std::string& err);

    /** Decode inbound protobuf payload described by msg_id and merge into state root, then run triggers. */
    void on_message(std::uint32_t msg_id, const std::uint8_t* payload, std::size_t len);

    /** Re-evaluate triggers (rolling windows, for-duration timers, level triggers). */
    void tick();

    bool has_spec() const { return static_cast<bool>(spec_); }
    const LoadedSpec* active_spec() const { return spec_.get(); }
    StateTree& state() { return state_; }
    const StateTree& state() const { return state_; }

private:
    std::unique_ptr<LoadedSpec> spec_;
    StateTree state_;
    Decoder decoder_;
    Encoder encoder_;
    ExprEvaluator expr_;
    TriggerDispatcher triggers_;

    IClock* clock_ = nullptr;
    IHandlerRegistry* handlers_ = nullptr;
    IEmitSink* emit_ = nullptr;

    std::uint64_t now_ms() const;
    void run_triggers();
};

} // namespace proto_automations
