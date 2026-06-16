# Behavior Tree Runtime — Status-Driven Hierarchical Control

A behavior-tree (BT) execution layer for the `Engine`, complementing the flat reactive
`Trigger` model. BTs add the control-flow primitives a flat ECA engine lacks: a tri-state
node status (`RUNNING`/`SUCCESS`/`FAILURE`), composite nodes (Sequence/Fallback/Parallel),
and cancellable long-running actions with top-down `halt()`. The target use case is
autonomous-drone arbitration — a reactive priority tree that preempts a running maneuver
when a higher-priority safety guard fires.

This PRD covers **Gap 1** (status + node contract) and **Gap 2** (composites) from the
[behavior-trees gap analysis](../../dev/1-WIP/behavior-trees-gap-analysis.md), plus the
minimal action-runtime port required to make action leaves runnable.

## Concepts

### Node status

Every BT node, when ticked, returns one of three statuses:

| Status | Meaning |
|--------|---------|
| `kSuccess` | The node completed successfully this tick. |
| `kFailure` | The node failed this tick. |
| `kRunning` | The node is still in progress and should be ticked again next cycle. |

`RUNNING` is the concept with no analog in the flat trigger model: it lets an action
("fly to waypoint") span many ticks and lets composites suspend and resume.

### Tree, nodes, blackboard

A `BehaviorTree` is a flat **node pool** (mirroring the `ExprNode` DAG layout) plus a
`root_index`. Nodes reference children by index. The shared `StateTree` is the
**blackboard**: Condition leaves read it through the existing `ExprEvaluator`; the host
mutates it via messages / `set_value`, and BT actions affect the world through the
`IActionRuntime` port.

### Leaves

- **Condition leaf** — reuses an existing `expr_nodes` entry (`condition_root`). Returns
  `kSuccess` if the expression is truthy, `kFailure` otherwise. Never `kRunning`,
  side-effect-free (matches BT condition semantics).
- **Action leaf** — delegates to the `IActionRuntime` port keyed by `action_id` (with
  optional static `ScalarConst` args). Returns the runtime's status; `halt()` cancels an
  in-flight action.

## Node Semantics

| Node | RUNNING | SUCCESS | FAILURE | `halt()` |
|------|---------|---------|---------|----------|
| Sequence (memory) | a child returns RUNNING; cursor retained | all children SUCCESS | a child FAILURE | halt running child; reset cursor |
| ReactiveSequence | re-tick from child 0; first child RUNNING (all prior SUCCESS) | all children SUCCESS this tick | first child FAILURE; halt running child | halt running child |
| Fallback (memory) | a child returns RUNNING; cursor retained | a child SUCCESS | all children FAILURE | halt running child; reset cursor |
| ReactiveFallback | re-tick from child 0; first child RUNNING (all prior FAILURE) | first child SUCCESS; halt lower running child | all children FAILURE this tick | halt running child |
| Parallel | thresholds not yet met | `success_threshold` children SUCCESS | `failure_threshold` children FAILURE | halt all unfinished children |
| Condition | never | expression truthy | expression falsy | no-op |
| Action | runtime returns RUNNING | runtime SUCCESS | runtime FAILURE | if running, `halt_action(id)` (idempotent) |

- **Empty composites**: Sequence and Parallel → `kSuccess`; Fallback → `kFailure`.
- **Memory vs. reactive**: memory composites keep a cursor and do not re-tick completed
  children; reactive composites re-tick from the first child every cycle (the mechanism for
  per-tick safety re-checks and priority preemption).
- **Halt propagation**: `halt()` flows top-down; only the path to running leaves does
  meaningful work (e.g. calling `halt_action`).

## Wire Format

```protobuf
enum BtNodeKind {
  BT_NODE_KIND_SEQUENCE = 0;           // memory
  BT_NODE_KIND_REACTIVE_SEQUENCE = 1;
  BT_NODE_KIND_FALLBACK = 2;           // memory
  BT_NODE_KIND_REACTIVE_FALLBACK = 3;
  BT_NODE_KIND_PARALLEL = 4;
  BT_NODE_KIND_CONDITION = 5;
  BT_NODE_KIND_ACTION = 6;
}

message BtNode {
  BtNodeKind kind = 1;
  repeated uint32 child_indices = 2;    // composites: indices into BehaviorTree.nodes
  uint32 condition_root = 3;            // CONDITION: index into AutomationSpec.expr_nodes
  uint32 action_id = 4;                 // ACTION: id passed to IActionRuntime
  repeated ScalarConst action_args = 5; // ACTION: static args
  uint32 success_threshold = 6;         // PARALLEL: M-of-N success (0 => all children)
  uint32 failure_threshold = 7;         // PARALLEL: F-of-N failure (0 => one child)
}

message BehaviorTree {
  repeated BtNode nodes = 1;            // flat pool; node referenced by root_index
  uint32 root_index = 2;
}

message AutomationSpec {
  // ... existing fields 1-6 ...
  repeated BehaviorTree behavior_trees = 7;  // NEW — additive
}
```

Additions are additive: new message types, a new enum, and a new `AutomationSpec` field
(tag 7). No existing wire-format constant changes.

## C++ Core

```cpp
// action_runtime.hpp
enum class NodeStatus { kSuccess, kFailure, kRunning };

class IActionRuntime {
public:
    virtual ~IActionRuntime() = default;
    virtual NodeStatus tick_action(uint32_t action_id,
                                   const Value* args, size_t arg_count) = 0;
    virtual void halt_action(uint32_t action_id) = 0;
};

// behavior_tree.hpp
struct BtContext {
    StateTree* state;
    const LoadedSpec* spec;
    ExprEvaluator* expr;
    IActionRuntime* actions;
    uint64_t now_ms;
};

class BehaviorNode {
public:
    virtual ~BehaviorNode();
    virtual NodeStatus tick(BtContext& ctx) = 0;
    virtual void halt(BtContext& ctx) {}
};

class BehaviorTreeRunner {
public:
    NodeStatus tick(BtContext& ctx);
    void halt(BtContext& ctx);
};

std::unique_ptr<BehaviorTreeRunner>
build_tree(const proto_automations_BehaviorTree& wire, std::string& err);
```

Subclasses: `SequenceNode`, `ReactiveSequenceNode`, `FallbackNode`,
`ReactiveFallbackNode`, `ParallelNode`, `ConditionNode`, `ActionNode`. Children are owned
by `std::unique_ptr`, built once at `load_spec` (setup-time allocation; no per-tick heap
use — honors the embedded static-buffer constraint).

The wire C structs are `proto_automations_BehaviorTree` / `proto_automations_BtNode`; the
runtime C++ classes are `BehaviorTreeRunner` / `BehaviorNode`.

## Behavior

- **Tick-driven**: trees tick on `Engine::tick()` only — the standard BT cadence (10–50 Hz
  for a drone). Messages and `set_value` update the blackboard; the next tick reacts. This
  guarantees a bounded one-tick preemption latency for reactive guards.
- **Tick ordering** within `process_tick()`: derived values → BT trees → triggers. Derived
  state is computed first, behaviors act on it, then reactive triggers run.
- **Engine API**: `Engine::set_action_runtime(IActionRuntime*)` injects the port (null-safe,
  mirroring `set_handlers`). Each non-paused slot's trees tick against the shared blackboard.
- **Pause interaction**: `pause(name)` freezes ticking and **preserves** tree state (cursors,
  running actions) — consistent with derived-value pause semantics; does not halt.
- **Unload / hot reload**: running trees are **halted** (so `halt_action` cleanup runs)
  before the slot is removed or rebuilt.

## Validation

For each `behavior_trees[i]`:

- `root_index` within `nodes` range.
- Every `child_indices` entry within `nodes` range.
- `CONDITION.condition_root` is a valid `expr_nodes` index; `CONDITION`/`ACTION` are leaves
  (no children).
- `PARALLEL`: `success_threshold` and `failure_threshold` ≤ child count.
- **Tree integrity**: each reachable node has at most one parent; no cycles. Multi-parent or
  cyclic pools are rejected as `kValidateFailed`.

## Relationship to Triggers & the Expression DAG

| | `Trigger` (ECA) | Behavior Tree |
|---|---|---|
| Shape | flat list of independent rules | hierarchy with status propagation |
| Outcome | fire-and-forget actions | RUNNING/SUCCESS/FAILURE; cancellable |
| Arbitration | all matching rules fire | priority + exclusivity (Fallback) |
| Sequencing | none (incidental order) | Sequence with cross-tick cursor |
| Cadence | every state change + tick | tick only |
| Conditions | `ExprNode` DAG | **same** `ExprNode` DAG (reused as Condition leaves) |
| Shared state | `StateTree` | **same** `StateTree` (blackboard) |

Out of scope for this slice (deferred): rich action lifecycle and expression-evaluated
action args (Gap 3), decorators (Gap 7), scoped/sub-tree blackboards and port remapping
(Gap 8), and BT authoring in the YAML/WASM toolchain.
