#pragma once

#include <Arduino.h>

#include <functional>
#include <map>
#include <memory>

#include "proto_automations/engine.hpp"

/**
 * Arduino-facing facade: wires millis() as clock and std::function adapters for ports.
 */
class ProtoAutomations : public proto_automations::IClock {
public:
    ProtoAutomations();
    ~ProtoAutomations();

    proto_automations::Engine::LoadResult load_spec(const uint8_t* data, size_t len, String& err_out);

    void on_message(uint32_t msg_id, const uint8_t* payload, size_t len);

    /** Call from loop(): advances timer-driven triggers (windows, for-duration, LEVEL). */
    void tick();

    using HandlerFn = std::function<bool(const proto_automations::Value* args, size_t arg_count)>;
    void register_handler(const char* name, HandlerFn fn);

    using EmitFn = std::function<void(uint32_t message_id, const uint8_t* data, size_t len)>;
    void set_emit_sink(EmitFn fn);

    proto_automations::Engine& engine() { return engine_; }

    std::uint64_t now_ms() const override;

private:
    struct Registry;

    std::unique_ptr<Registry> registry_;
    proto_automations::Engine engine_;
};
