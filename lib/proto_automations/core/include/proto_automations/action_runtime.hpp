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
 * Port for executing behavior-tree action leaves.
 *
 * An action instance is identified by a stable `handle` (unique per tree node, so the same
 * `action_id` used in two places is tracked independently). The lifecycle is:
 *   start_action  — first tick after the node becomes active (idle -> running)
 *   tick_action   — every subsequent tick while the instance reports kRunning
 *   halt_action   — the instance is preempted/cancelled (must leave hardware safe)
 *
 * `args` are the per-tick evaluated argument values (from the node's arg expressions).
 * On a kSuccess return the implementation may populate `out_result`; if the node declares a
 * result path the engine writes that value to the blackboard.
 */
class IActionRuntime {
public:
    virtual ~IActionRuntime() = default;

    virtual NodeStatus start_action(std::uint32_t handle, std::uint32_t action_id,
                                    const Value* args, std::size_t arg_count,
                                    Value& out_result) = 0;

    virtual NodeStatus tick_action(std::uint32_t handle, std::uint32_t action_id,
                                   const Value* args, std::size_t arg_count,
                                   Value& out_result) = 0;

    virtual void halt_action(std::uint32_t handle, std::uint32_t action_id) = 0;
};

} // namespace proto_automations
