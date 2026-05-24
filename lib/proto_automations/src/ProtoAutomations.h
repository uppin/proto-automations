#pragma once

#include <Arduino.h>

#include <functional>
#include <map>
#include <memory>

#include "proto_automations/engine.hpp"

/**
 * Arduino-facing facade: wires millis() as clock and std::function adapters for ports.
 * Supports multiple named automations via Engine.
 */
class ProtoAutomations : public proto_automations::IClock {
public:
    using LoadResult = proto_automations::Engine::LoadResult;

    ProtoAutomations();
    ~ProtoAutomations();

    LoadResult load_spec(const char* name, const uint8_t* data, size_t len, String& err_out);
    LoadResult load_spec(const uint8_t* data, size_t len, String& err_out);

    bool unload(const char* name);
    bool pause(const char* name);
    bool resume(const char* name);

    bool has_automation(const char* name) const;
    bool is_paused(const char* name) const;

    void on_message(uint32_t msg_id, const uint8_t* payload, size_t len);

    /** Call from loop(): advances timer-driven triggers (windows, for-duration, LEVEL). */
    void tick();

    using HandlerFn = std::function<bool(const proto_automations::Value* args, size_t arg_count)>;
    void register_handler(const char* name, HandlerFn fn);

    using EmitFn = std::function<void(uint32_t message_id, const uint8_t* data, size_t len)>;
    void set_emit_sink(EmitFn fn);

    using WatchId = proto_automations::StateTree::WatchId;
    using WatchFn = proto_automations::StateTree::WatchFn;

    void set_value(const std::vector<uint32_t>& path, proto_automations::Value val);
    void set_values(std::vector<std::pair<std::vector<uint32_t>, proto_automations::Value>> assignments);

    WatchId watch(const std::vector<uint32_t>& path, WatchFn fn);
    bool unwatch(WatchId id);

    const proto_automations::Metrics& metrics() const;
    const proto_automations::Metrics* automation_metrics(const char* name) const;
    void reset_metrics();
    void reset_metrics(const char* name);

    proto_automations::Engine& engine() { return engine_; }

    std::uint64_t now_ms() const override;

private:
    struct Registry;

    std::unique_ptr<Registry> registry_;
    proto_automations::Engine engine_;
};
