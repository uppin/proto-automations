#pragma once

#include "automation_spec.pb.h"
#include "proto_automations/action_runtime.hpp"
#include "proto_automations/value.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace proto_automations {

class StateTree;
class ExprEvaluator;
struct LoadedSpec;

/** Per-tick environment threaded through a behavior tree. */
struct BtContext {
    StateTree* state = nullptr;
    const LoadedSpec* spec = nullptr;
    ExprEvaluator* expr = nullptr;
    IActionRuntime* actions = nullptr;
    std::uint64_t now_ms = 0;
};

/** Abstract behavior-tree node. */
class BehaviorNode {
public:
    virtual ~BehaviorNode();
    virtual NodeStatus tick(BtContext& ctx) = 0;
    /** Cancel any in-progress work in this subtree and return to an idle state. */
    virtual void halt(BtContext& ctx) { (void)ctx; }
};

/** Base for nodes that own an ordered list of children. */
class CompositeNode : public BehaviorNode {
public:
    void add_child(std::unique_ptr<BehaviorNode> child);
    std::size_t child_count() const { return children_.size(); }
    /** Called by the builder once all children are added; pre-allocates per-child buffers. */
    virtual void finalize() {}

protected:
    /** Halt children from index `from` onward (used for priority preemption). */
    void halt_children(BtContext& ctx, std::size_t from = 0);
    std::vector<std::unique_ptr<BehaviorNode>> children_;
};

/** AND with memory: resumes at the running child; fails on first child failure. */
class SequenceNode final : public CompositeNode {
public:
    NodeStatus tick(BtContext& ctx) override;
    void halt(BtContext& ctx) override;

private:
    std::size_t cursor_ = 0;
};

/** AND, re-evaluated from the first child every tick (per-tick guard re-checks). */
class ReactiveSequenceNode final : public CompositeNode {
public:
    NodeStatus tick(BtContext& ctx) override;
    void halt(BtContext& ctx) override;
};

/** Priority OR with memory: resumes at the running child; succeeds on first child success. */
class FallbackNode final : public CompositeNode {
public:
    NodeStatus tick(BtContext& ctx) override;
    void halt(BtContext& ctx) override;

private:
    std::size_t cursor_ = 0;
};

/** Priority OR, re-evaluated from the first child every tick (preemption). */
class ReactiveFallbackNode final : public CompositeNode {
public:
    NodeStatus tick(BtContext& ctx) override;
    void halt(BtContext& ctx) override;
};

/** Ticks all children each cycle; resolves on M-of-N success / F-of-N failure thresholds. */
class ParallelNode final : public CompositeNode {
public:
    ParallelNode(std::uint32_t success_threshold, std::uint32_t failure_threshold);
    NodeStatus tick(BtContext& ctx) override;
    void halt(BtContext& ctx) override;
    void finalize() override;

private:
    void reset();
    std::uint32_t success_threshold_;
    std::uint32_t failure_threshold_;
    std::vector<bool> done_;
    std::uint32_t success_count_ = 0;
    std::uint32_t failure_count_ = 0;
};

/** Base for single-child decorators; uses children_[0]. */
class DecoratorNode : public CompositeNode {};

/** Inverts a terminal child status (SUCCESS<->FAILURE); RUNNING passes through. */
class InverterNode final : public DecoratorNode {
public:
    NodeStatus tick(BtContext& ctx) override;
    void halt(BtContext& ctx) override;
};

/** Re-runs the child on FAILURE up to `max_attempts` total attempts. */
class RetryNode final : public DecoratorNode {
public:
    explicit RetryNode(std::uint32_t max_attempts);
    NodeStatus tick(BtContext& ctx) override;
    void halt(BtContext& ctx) override;

private:
    std::uint32_t max_attempts_;
    std::uint32_t attempts_ = 0;
};

/** Re-runs the child on SUCCESS up to `count` times. */
class RepeatNode final : public DecoratorNode {
public:
    explicit RepeatNode(std::uint32_t count);
    NodeStatus tick(BtContext& ctx) override;
    void halt(BtContext& ctx) override;

private:
    std::uint32_t count_;
    std::uint32_t done_ = 0;
};

/** Fails (and halts the child) if the child stays RUNNING longer than timeout_ms. */
class TimeoutNode final : public DecoratorNode {
public:
    explicit TimeoutNode(std::uint64_t timeout_ms);
    NodeStatus tick(BtContext& ctx) override;
    void halt(BtContext& ctx) override;

private:
    std::uint64_t timeout_ms_;
    std::uint64_t start_ms_ = 0;
    bool running_ = false;
};

/** Maps a terminal child status to a fixed result; RUNNING passes through. */
class ForceResultNode final : public DecoratorNode {
public:
    explicit ForceResultNode(NodeStatus forced);
    NodeStatus tick(BtContext& ctx) override;
    void halt(BtContext& ctx) override;

private:
    NodeStatus forced_;
};

/** Leaf evaluating an expression-pool node: truthy -> kSuccess, falsy -> kFailure. */
class ConditionNode final : public BehaviorNode {
public:
    explicit ConditionNode(std::uint32_t condition_root);
    NodeStatus tick(BtContext& ctx) override;

private:
    std::uint32_t condition_root_;
};

/**
 * Leaf delegating to IActionRuntime. Evaluates its argument expressions each tick, drives the
 * start/tick/halt lifecycle via a per-instance handle, and writes the runtime's result to the
 * blackboard at result_path on success.
 */
class ActionNode final : public BehaviorNode {
public:
    ActionNode(std::uint32_t handle, std::uint32_t action_id,
               std::vector<std::uint32_t> arg_exprs, std::vector<std::uint32_t> result_path);
    NodeStatus tick(BtContext& ctx) override;
    void halt(BtContext& ctx) override;

private:
    std::uint32_t handle_;
    std::uint32_t action_id_;
    std::vector<std::uint32_t> arg_exprs_;
    std::vector<std::uint32_t> result_path_;
    std::vector<Value> arg_buf_;
    bool running_ = false;
};

/** Owns a root node and drives ticking / halting of one tree. */
class BehaviorTreeRunner {
public:
    explicit BehaviorTreeRunner(std::unique_ptr<BehaviorNode> root);
    NodeStatus tick(BtContext& ctx);
    void halt(BtContext& ctx);
    BehaviorNode* root() const { return root_.get(); }

private:
    std::unique_ptr<BehaviorNode> root_;
};

/**
 * Structural validation of a wire BehaviorTree: root in range, child indices in range,
 * leaves childless, parallel thresholds <= child count, and a single-parent acyclic shape.
 * condition_root is bounds-checked against expr_node_count (pass the spec's expr_nodes_count;
 * use a count covering all referenced roots when the pool is unknown).
 */
bool validate_behavior_tree(const proto_automations_BehaviorTree& wire,
                            std::uint32_t expr_node_count, std::string& err);

/**
 * Construct a runtime tree from a decoded wire BehaviorTree, resolving child indices into
 * owned children. Returns nullptr with err set on a malformed pool.
 */
std::unique_ptr<BehaviorTreeRunner> build_tree(const proto_automations_BehaviorTree& wire,
                                               std::string& err);

} // namespace proto_automations
