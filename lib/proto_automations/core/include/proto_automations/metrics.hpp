#pragma once

#include <cstdint>

namespace proto_automations {

struct Metrics {
    std::uint64_t messages_received = 0;
    std::uint64_t messages_decoded = 0;
    std::uint64_t state_changes = 0;
    std::uint64_t triggers_fired = 0;
    std::uint64_t trigger_evaluations = 0;
    std::uint64_t actions_executed = 0;
    std::uint64_t call_handler_count = 0;
    std::uint64_t emit_message_count = 0;
    std::uint64_t set_state_count = 0;
    std::uint64_t ticks = 0;
    std::uint64_t watch_notifications = 0;
    std::uint64_t spec_loads = 0;

    void reset() { *this = Metrics{}; }
};

namespace metrics_tags {
    constexpr std::uint32_t kRoot = 0xFFFE;
    constexpr std::uint32_t kGlobal = 1;
    constexpr std::uint32_t kPerAuto = 2;

    constexpr std::uint32_t kMessagesReceived = 1;
    constexpr std::uint32_t kMessagesDecoded = 2;
    constexpr std::uint32_t kStateChanges = 3;
    constexpr std::uint32_t kTriggersFired = 4;
    constexpr std::uint32_t kTriggerEvaluations = 5;
    constexpr std::uint32_t kActionsExecuted = 6;
    constexpr std::uint32_t kCallHandlerCount = 7;
    constexpr std::uint32_t kEmitMessageCount = 8;
    constexpr std::uint32_t kSetStateCount = 9;
    constexpr std::uint32_t kTicks = 10;
    constexpr std::uint32_t kWatchNotifications = 11;
    constexpr std::uint32_t kSpecLoads = 12;
}

} // namespace proto_automations
