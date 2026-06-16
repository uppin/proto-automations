#pragma once

#include <cstddef>
#include <cstdint>

namespace proto_automations {

struct Value;

/** Tri-state result of ticking a behavior-tree node. */
enum class NodeStatus {
    kSuccess,
    kFailure,
    kRunning,
};

/**
 * Port for executing behavior-tree action leaves. An action is identified by a stable
 * action_id; tick_action is called once per tree tick while the action is on the active
 * path, and halt_action cancels an in-flight action so the host can leave hardware safe.
 */
class IActionRuntime {
public:
    virtual ~IActionRuntime() = default;

    /** Advance the action; returns kRunning while in progress, kSuccess/kFailure when done. */
    virtual NodeStatus tick_action(std::uint32_t action_id, const Value* args,
                                   std::size_t arg_count) = 0;

    /** Cancel an in-flight action (must be safe to call when not running). */
    virtual void halt_action(std::uint32_t action_id) = 0;
};

} // namespace proto_automations
