#include "proto_automations/behavior_tree.hpp"

#include "proto_automations/evaluator.hpp"
#include "proto_automations/loaded_spec.hpp"
#include "proto_automations/state_tree.hpp"

#include <limits>

namespace proto_automations {

BehaviorNode::~BehaviorNode() = default;

// ── CompositeNode ─────────────────────────────────────────────────────────────

void CompositeNode::add_child(std::unique_ptr<BehaviorNode> child) {
    children_.push_back(std::move(child));
}

void CompositeNode::halt_children(BtContext& ctx, std::size_t from) {
    for (std::size_t i = from; i < children_.size(); ++i)
        children_[i]->halt(ctx);
}

// ── SequenceNode (memory) ─────────────────────────────────────────────────────

NodeStatus SequenceNode::tick(BtContext& ctx) {
    while (cursor_ < children_.size()) {
        NodeStatus s = children_[cursor_]->tick(ctx);
        if (s == NodeStatus::kRunning)
            return NodeStatus::kRunning;
        if (s == NodeStatus::kFailure) {
            cursor_ = 0;
            return NodeStatus::kFailure;
        }
        ++cursor_;
    }
    cursor_ = 0;
    return NodeStatus::kSuccess;
}

void SequenceNode::halt(BtContext& ctx) {
    halt_children(ctx);
    cursor_ = 0;
}

// ── ReactiveSequenceNode ──────────────────────────────────────────────────────

NodeStatus ReactiveSequenceNode::tick(BtContext& ctx) {
    for (std::size_t i = 0; i < children_.size(); ++i) {
        NodeStatus s = children_[i]->tick(ctx);
        if (s == NodeStatus::kFailure) {
            halt_children(ctx, i + 1);
            return NodeStatus::kFailure;
        }
        if (s == NodeStatus::kRunning) {
            halt_children(ctx, i + 1);
            return NodeStatus::kRunning;
        }
    }
    return NodeStatus::kSuccess;
}

void ReactiveSequenceNode::halt(BtContext& ctx) { halt_children(ctx); }

// ── FallbackNode (memory) ─────────────────────────────────────────────────────

NodeStatus FallbackNode::tick(BtContext& ctx) {
    while (cursor_ < children_.size()) {
        NodeStatus s = children_[cursor_]->tick(ctx);
        if (s == NodeStatus::kRunning)
            return NodeStatus::kRunning;
        if (s == NodeStatus::kSuccess) {
            cursor_ = 0;
            return NodeStatus::kSuccess;
        }
        ++cursor_;
    }
    cursor_ = 0;
    return NodeStatus::kFailure;
}

void FallbackNode::halt(BtContext& ctx) {
    halt_children(ctx);
    cursor_ = 0;
}

// ── ReactiveFallbackNode ──────────────────────────────────────────────────────

NodeStatus ReactiveFallbackNode::tick(BtContext& ctx) {
    for (std::size_t i = 0; i < children_.size(); ++i) {
        NodeStatus s = children_[i]->tick(ctx);
        if (s == NodeStatus::kSuccess) {
            halt_children(ctx, i + 1);
            return NodeStatus::kSuccess;
        }
        if (s == NodeStatus::kRunning) {
            halt_children(ctx, i + 1);
            return NodeStatus::kRunning;
        }
    }
    return NodeStatus::kFailure;
}

void ReactiveFallbackNode::halt(BtContext& ctx) { halt_children(ctx); }

// ── ParallelNode ──────────────────────────────────────────────────────────────

ParallelNode::ParallelNode(std::uint32_t success_threshold, std::uint32_t failure_threshold)
    : success_threshold_(success_threshold), failure_threshold_(failure_threshold) {}

void ParallelNode::finalize() { done_.assign(children_.size(), false); }

void ParallelNode::reset() {
    done_.assign(children_.size(), false);
    success_count_ = 0;
    failure_count_ = 0;
}

NodeStatus ParallelNode::tick(BtContext& ctx) {
    const std::size_t n = children_.size();
    if (n == 0)
        return NodeStatus::kSuccess;
    if (done_.size() != n)
        reset(); // fallback when constructed without finalize(); the builder pre-sizes

    const std::uint32_t need_success =
        success_threshold_ ? success_threshold_ : static_cast<std::uint32_t>(n);
    const std::uint32_t need_failure = failure_threshold_ ? failure_threshold_ : 1u;

    for (std::size_t i = 0; i < n; ++i) {
        if (done_[i])
            continue;
        NodeStatus s = children_[i]->tick(ctx);
        if (s == NodeStatus::kRunning)
            continue;
        done_[i] = true;
        if (s == NodeStatus::kSuccess)
            ++success_count_;
        else
            ++failure_count_;
    }

    if (success_count_ >= need_success) {
        halt_children(ctx);
        reset();
        return NodeStatus::kSuccess;
    }
    if (failure_count_ >= need_failure) {
        halt_children(ctx);
        reset();
        return NodeStatus::kFailure;
    }
    return NodeStatus::kRunning;
}

void ParallelNode::halt(BtContext& ctx) {
    halt_children(ctx);
    reset();
}

// ── Decorators ────────────────────────────────────────────────────────────────

NodeStatus InverterNode::tick(BtContext& ctx) {
    if (children_.empty())
        return NodeStatus::kFailure;
    NodeStatus s = children_[0]->tick(ctx);
    if (s == NodeStatus::kSuccess)
        return NodeStatus::kFailure;
    if (s == NodeStatus::kFailure)
        return NodeStatus::kSuccess;
    return NodeStatus::kRunning;
}
void InverterNode::halt(BtContext& ctx) { halt_children(ctx); }

RetryNode::RetryNode(std::uint32_t max_attempts) : max_attempts_(max_attempts) {}
NodeStatus RetryNode::tick(BtContext& ctx) {
    if (children_.empty())
        return NodeStatus::kFailure;
    NodeStatus s = children_[0]->tick(ctx);
    if (s == NodeStatus::kSuccess) {
        attempts_ = 0;
        return NodeStatus::kSuccess;
    }
    if (s == NodeStatus::kFailure) {
        ++attempts_;
        if (attempts_ < max_attempts_) {
            children_[0]->halt(ctx); // reset child for the next attempt
            return NodeStatus::kRunning;
        }
        attempts_ = 0;
        return NodeStatus::kFailure;
    }
    return NodeStatus::kRunning;
}
void RetryNode::halt(BtContext& ctx) {
    halt_children(ctx);
    attempts_ = 0;
}

RepeatNode::RepeatNode(std::uint32_t count) : count_(count) {}
NodeStatus RepeatNode::tick(BtContext& ctx) {
    if (children_.empty())
        return NodeStatus::kSuccess;
    NodeStatus s = children_[0]->tick(ctx);
    if (s == NodeStatus::kFailure) {
        done_ = 0;
        return NodeStatus::kFailure;
    }
    if (s == NodeStatus::kSuccess) {
        ++done_;
        if (done_ < count_) {
            children_[0]->halt(ctx);
            return NodeStatus::kRunning;
        }
        done_ = 0;
        return NodeStatus::kSuccess;
    }
    return NodeStatus::kRunning;
}
void RepeatNode::halt(BtContext& ctx) {
    halt_children(ctx);
    done_ = 0;
}

TimeoutNode::TimeoutNode(std::uint64_t timeout_ms) : timeout_ms_(timeout_ms) {}
NodeStatus TimeoutNode::tick(BtContext& ctx) {
    if (children_.empty())
        return NodeStatus::kFailure;
    if (!running_) {
        start_ms_ = ctx.now_ms;
        running_ = true;
    }
    if (ctx.now_ms - start_ms_ >= timeout_ms_) {
        children_[0]->halt(ctx);
        running_ = false;
        return NodeStatus::kFailure;
    }
    NodeStatus s = children_[0]->tick(ctx);
    if (s != NodeStatus::kRunning)
        running_ = false;
    return s;
}
void TimeoutNode::halt(BtContext& ctx) {
    halt_children(ctx);
    running_ = false;
}

ForceResultNode::ForceResultNode(NodeStatus forced) : forced_(forced) {}
NodeStatus ForceResultNode::tick(BtContext& ctx) {
    if (children_.empty())
        return forced_;
    NodeStatus s = children_[0]->tick(ctx);
    return s == NodeStatus::kRunning ? NodeStatus::kRunning : forced_;
}
void ForceResultNode::halt(BtContext& ctx) { halt_children(ctx); }

// ── ConditionNode ─────────────────────────────────────────────────────────────

ConditionNode::ConditionNode(std::uint32_t condition_root) : condition_root_(condition_root) {}

NodeStatus ConditionNode::tick(BtContext& ctx) {
    if (!ctx.spec || !ctx.expr || !ctx.state)
        return NodeStatus::kFailure;
    std::string err;
    bool truthy =
        ctx.expr->eval_bool(*ctx.spec, condition_root_, *ctx.state, ctx.now_ms, err);
    return truthy ? NodeStatus::kSuccess : NodeStatus::kFailure;
}

// ── ActionNode ────────────────────────────────────────────────────────────────

ActionNode::ActionNode(std::uint32_t handle, std::uint32_t action_id,
                       std::vector<std::uint32_t> arg_exprs,
                       std::vector<std::uint32_t> result_path)
    : handle_(handle), action_id_(action_id), arg_exprs_(std::move(arg_exprs)),
      result_path_(std::move(result_path)), arg_buf_(arg_exprs_.size()) {}

NodeStatus ActionNode::tick(BtContext& ctx) {
    if (!ctx.actions) {
        running_ = false;
        return NodeStatus::kFailure;
    }
    if (ctx.expr && ctx.spec && ctx.state) {
        std::string err;
        for (std::size_t i = 0; i < arg_exprs_.size(); ++i)
            ctx.expr->eval_as_value(*ctx.spec, arg_exprs_[i], *ctx.state, ctx.now_ms,
                                    arg_buf_[i], err);
    }
    const Value* args = arg_buf_.empty() ? nullptr : arg_buf_.data();
    Value result;
    NodeStatus s =
        running_ ? ctx.actions->tick_action(handle_, action_id_, args, arg_buf_.size(), result)
                 : ctx.actions->start_action(handle_, action_id_, args, arg_buf_.size(), result);
    running_ = (s == NodeStatus::kRunning);
    if (s == NodeStatus::kSuccess && !result_path_.empty() && ctx.state)
        ctx.state->set_at_path(result_path_, std::move(result));
    return s;
}

void ActionNode::halt(BtContext& ctx) {
    if (running_ && ctx.actions)
        ctx.actions->halt_action(handle_, action_id_);
    running_ = false;
}

// ── BehaviorTreeRunner ────────────────────────────────────────────────────────

BehaviorTreeRunner::BehaviorTreeRunner(std::unique_ptr<BehaviorNode> root)
    : root_(std::move(root)) {}

NodeStatus BehaviorTreeRunner::tick(BtContext& ctx) {
    return root_ ? root_->tick(ctx) : NodeStatus::kSuccess;
}

void BehaviorTreeRunner::halt(BtContext& ctx) {
    if (root_)
        root_->halt(ctx);
}

// ── Validation & build ────────────────────────────────────────────────────────

namespace {

bool is_composite(proto_automations_BtNodeKind kind) {
    switch (kind) {
    case proto_automations_BtNodeKind_BT_NODE_KIND_SEQUENCE:
    case proto_automations_BtNodeKind_BT_NODE_KIND_REACTIVE_SEQUENCE:
    case proto_automations_BtNodeKind_BT_NODE_KIND_FALLBACK:
    case proto_automations_BtNodeKind_BT_NODE_KIND_REACTIVE_FALLBACK:
    case proto_automations_BtNodeKind_BT_NODE_KIND_PARALLEL:
        return true;
    default:
        return false;
    }
}

bool is_decorator(proto_automations_BtNodeKind kind) {
    switch (kind) {
    case proto_automations_BtNodeKind_BT_NODE_KIND_INVERTER:
    case proto_automations_BtNodeKind_BT_NODE_KIND_RETRY:
    case proto_automations_BtNodeKind_BT_NODE_KIND_REPEAT:
    case proto_automations_BtNodeKind_BT_NODE_KIND_TIMEOUT:
    case proto_automations_BtNodeKind_BT_NODE_KIND_FORCE_SUCCESS:
    case proto_automations_BtNodeKind_BT_NODE_KIND_FORCE_FAILURE:
        return true;
    default:
        return false;
    }
}

bool validate_node(const proto_automations_BehaviorTree& wire, std::uint32_t idx,
                   std::uint32_t expr_node_count, std::vector<bool>& visited,
                   std::string& err) {
    if (idx >= wire.nodes_count) {
        err = "bt child index out of range";
        return false;
    }
    if (visited[idx]) {
        err = "bt node referenced more than once (cycle or shared parent)";
        return false;
    }
    visited[idx] = true;

    const proto_automations_BtNode& n = wire.nodes[idx];
    const pb_size_t child_count = n.child_indices_count;

    if (is_composite(n.kind)) {
        if (n.kind == proto_automations_BtNodeKind_BT_NODE_KIND_PARALLEL) {
            if (n.success_threshold > child_count || n.failure_threshold > child_count) {
                err = "bt parallel threshold exceeds child count";
                return false;
            }
        }
    } else if (is_decorator(n.kind)) {
        if (child_count != 1) {
            err = "bt decorator needs exactly one child";
            return false;
        }
        if ((n.kind == proto_automations_BtNodeKind_BT_NODE_KIND_RETRY ||
             n.kind == proto_automations_BtNodeKind_BT_NODE_KIND_REPEAT) &&
            n.decorator_n == 0) {
            err = "bt retry/repeat needs decorator_n >= 1";
            return false;
        }
        if (n.kind == proto_automations_BtNodeKind_BT_NODE_KIND_TIMEOUT && n.timeout_ms == 0) {
            err = "bt timeout needs timeout_ms > 0";
            return false;
        }
    } else {
        if (child_count != 0) {
            err = "bt leaf node has children";
            return false;
        }
        if (n.kind == proto_automations_BtNodeKind_BT_NODE_KIND_CONDITION &&
            n.condition_root >= expr_node_count) {
            err = "bt condition_root out of range";
            return false;
        }
        if (n.kind == proto_automations_BtNodeKind_BT_NODE_KIND_ACTION) {
            for (pb_size_t a = 0; a < n.action_arg_exprs_count; ++a) {
                if (n.action_arg_exprs[a] >= expr_node_count) {
                    err = "bt action arg expr out of range";
                    return false;
                }
            }
        }
    }

    for (pb_size_t c = 0; c < child_count; ++c) {
        if (!validate_node(wire, n.child_indices[c], expr_node_count, visited, err))
            return false;
    }
    return true;
}

std::unique_ptr<BehaviorNode> build_node(const proto_automations_BehaviorTree& wire,
                                         std::uint32_t idx, std::uint32_t& next_handle) {
    const proto_automations_BtNode& n = wire.nodes[idx];

    auto build_composite = [&](std::unique_ptr<CompositeNode> node) -> std::unique_ptr<BehaviorNode> {
        for (pb_size_t c = 0; c < n.child_indices_count; ++c)
            node->add_child(build_node(wire, n.child_indices[c], next_handle));
        node->finalize();
        return node;
    };

    switch (n.kind) {
    case proto_automations_BtNodeKind_BT_NODE_KIND_SEQUENCE:
        return build_composite(std::make_unique<SequenceNode>());
    case proto_automations_BtNodeKind_BT_NODE_KIND_REACTIVE_SEQUENCE:
        return build_composite(std::make_unique<ReactiveSequenceNode>());
    case proto_automations_BtNodeKind_BT_NODE_KIND_FALLBACK:
        return build_composite(std::make_unique<FallbackNode>());
    case proto_automations_BtNodeKind_BT_NODE_KIND_REACTIVE_FALLBACK:
        return build_composite(std::make_unique<ReactiveFallbackNode>());
    case proto_automations_BtNodeKind_BT_NODE_KIND_PARALLEL:
        return build_composite(
            std::make_unique<ParallelNode>(n.success_threshold, n.failure_threshold));
    case proto_automations_BtNodeKind_BT_NODE_KIND_INVERTER:
        return build_composite(std::make_unique<InverterNode>());
    case proto_automations_BtNodeKind_BT_NODE_KIND_RETRY:
        return build_composite(std::make_unique<RetryNode>(n.decorator_n));
    case proto_automations_BtNodeKind_BT_NODE_KIND_REPEAT:
        return build_composite(std::make_unique<RepeatNode>(n.decorator_n));
    case proto_automations_BtNodeKind_BT_NODE_KIND_TIMEOUT:
        return build_composite(std::make_unique<TimeoutNode>(n.timeout_ms));
    case proto_automations_BtNodeKind_BT_NODE_KIND_FORCE_SUCCESS:
        return build_composite(std::make_unique<ForceResultNode>(NodeStatus::kSuccess));
    case proto_automations_BtNodeKind_BT_NODE_KIND_FORCE_FAILURE:
        return build_composite(std::make_unique<ForceResultNode>(NodeStatus::kFailure));
    case proto_automations_BtNodeKind_BT_NODE_KIND_CONDITION:
        return std::make_unique<ConditionNode>(n.condition_root);
    case proto_automations_BtNodeKind_BT_NODE_KIND_ACTION: {
        std::vector<std::uint32_t> arg_exprs(n.action_arg_exprs,
                                             n.action_arg_exprs + n.action_arg_exprs_count);
        std::vector<std::uint32_t> result_path(n.result_path,
                                               n.result_path + n.result_path_count);
        return std::make_unique<ActionNode>(next_handle++, n.action_id, std::move(arg_exprs),
                                            std::move(result_path));
    }
    }
    return nullptr;
}

} // namespace

bool validate_behavior_tree(const proto_automations_BehaviorTree& wire,
                            std::uint32_t expr_node_count, std::string& err) {
    if (wire.nodes_count == 0) {
        err = "empty behavior tree";
        return false;
    }
    if (wire.root_index >= wire.nodes_count) {
        err = "bt root_index out of range";
        return false;
    }
    std::vector<bool> visited(wire.nodes_count, false);
    return validate_node(wire, wire.root_index, expr_node_count, visited, err);
}

std::unique_ptr<BehaviorTreeRunner> build_tree(const proto_automations_BehaviorTree& wire,
                                               std::string& err) {
    // condition_root is range-checked at spec load against the expr pool; here the pool is
    // unknown, so structural validation only.
    if (!validate_behavior_tree(wire, std::numeric_limits<std::uint32_t>::max(), err))
        return nullptr;
    std::uint32_t next_handle = 0;
    auto root = build_node(wire, wire.root_index, next_handle);
    if (!root) {
        err = "bt build failed";
        return nullptr;
    }
    return std::make_unique<BehaviorTreeRunner>(std::move(root));
}

} // namespace proto_automations
