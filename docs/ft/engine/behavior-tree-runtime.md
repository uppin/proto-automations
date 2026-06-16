# Behavior Tree Runtime — Status-Driven Hierarchical Control

A behavior-tree (BT) execution layer for the `Engine`, complementing the flat reactive
`Trigger` model. BTs add the control-flow primitives a flat ECA engine lacks: a tri-state
node status (`RUNNING`/`SUCCESS`/`FAILURE`), composite nodes (Sequence/Fallback/Parallel),
and cancellable long-running actions with top-down `halt()`. The target use case is
autonomous-drone arbitration — a reactive priority tree that preempts a running maneuver
when a higher-priority safety guard fires.

This PRD covers **Gap 1** (status + node contract), **Gap 2** (composites), **Gap 3**
(action lifecycle, expression-evaluated args, structured results) and **Gap 7**
(decorators) from the
[behavior-trees gap analysis](../../dev/1-WIP/behavior-trees-gap-analysis.md).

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
- **Action leaf** — delegates to the `IActionRuntime` port keyed by `action_id`, driving a
  start → tick → halt lifecycle via a per-instance handle. Arguments are `expr_nodes`
  indices (`action_arg_exprs`) evaluated against the blackboard each tick; on `kSuccess` the
  runtime's result is written to `result_path`. `halt()` cancels an in-flight action.

### Decorators

A **decorator** wraps exactly one child and transforms its status:

- **Inverter** — SUCCESS↔FAILURE; RUNNING passes through.
- **Retry(n)** — re-runs the child on FAILURE up to `n` total attempts (RUNNING between
  attempts), then FAILURE; SUCCESS passes.
- **Repeat(n)** — re-runs the child on SUCCESS up to `n` times (RUNNING between), then
  SUCCESS; FAILURE passes.
- **Timeout(ms)** — fails (and halts the child) if the child stays RUNNING for ≥ `ms`.
- **ForceSuccess / ForceFailure** — map any terminal status to a fixed result; RUNNING
  passes through.

## Node Semantics

| Node | RUNNING | SUCCESS | FAILURE | `halt()` |
|------|---------|---------|---------|----------|
| Sequence (memory) | a child returns RUNNING; cursor retained | all children SUCCESS | a child FAILURE | halt running child; reset cursor |
| ReactiveSequence | re-tick from child 0; first child RUNNING (all prior SUCCESS) | all children SUCCESS this tick | first child FAILURE; halt running child | halt running child |
| Fallback (memory) | a child returns RUNNING; cursor retained | a child SUCCESS | all children FAILURE | halt running child; reset cursor |
| ReactiveFallback | re-tick from child 0; first child RUNNING (all prior FAILURE) | first child SUCCESS; halt lower running child | all children FAILURE this tick | halt running child |
| Parallel | thresholds not yet met | `success_threshold` children SUCCESS | `failure_threshold` children FAILURE | halt all unfinished children |
| Condition | never | expression truthy | expression falsy | no-op |
| Action | runtime returns RUNNING | runtime SUCCESS | runtime FAILURE | if running, `halt_action` (idempotent) |
| Inverter | child RUNNING | child FAILURE | child SUCCESS | halt child |
| Retry(n) | child FAILURE with attempts left | child SUCCESS | child FAILURE after n attempts | halt child |
| Repeat(n) | child SUCCESS with reps left | child SUCCESS n times | child FAILURE | halt child |
| Timeout(ms) | child RUNNING within deadline | child SUCCESS | child FAILURE, or deadline exceeded | halt child |
| ForceSuccess/Failure | child RUNNING | forced (Success) | forced (Failure) | halt child |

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
  BT_NODE_KIND_INVERTER = 7;           // decorators (exactly one child)
  BT_NODE_KIND_RETRY = 8;
  BT_NODE_KIND_REPEAT = 9;
  BT_NODE_KIND_TIMEOUT = 10;
  BT_NODE_KIND_FORCE_SUCCESS = 11;
  BT_NODE_KIND_FORCE_FAILURE = 12;
}

message BtNode {
  reserved 5;                           // formerly action_args (static ScalarConst)
  BtNodeKind kind = 1;
  repeated uint32 child_indices = 2;    // composites/decorators: indices into BehaviorTree.nodes
  uint32 condition_root = 3;            // CONDITION: index into AutomationSpec.expr_nodes
  uint32 action_id = 4;                 // ACTION: id passed to IActionRuntime
  uint32 success_threshold = 6;         // PARALLEL: M-of-N success (0 => all children)
  uint32 failure_threshold = 7;         // PARALLEL: F-of-N failure (0 => one child)
  repeated uint32 action_arg_exprs = 8; // ACTION: expr_nodes indices evaluated per tick
  repeated uint32 result_path = 9;      // ACTION: state-tree path the result is written to
  uint32 decorator_n = 10;             // RETRY/REPEAT count
  uint64 timeout_ms = 11;              // TIMEOUT duration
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
    // First tick of an instance (idle -> running); populate out_result for kSuccess.
    virtual NodeStatus start_action(uint32_t handle, uint32_t action_id,
                                    const Value* args, size_t n, Value& out_result) = 0;
    // Subsequent ticks while kRunning.
    virtual NodeStatus tick_action(uint32_t handle, uint32_t action_id,
                                   const Value* args, size_t n, Value& out_result) = 0;
    virtual void halt_action(uint32_t handle, uint32_t action_id) = 0;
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

Subclasses: composites `SequenceNode`, `ReactiveSequenceNode`, `FallbackNode`,
`ReactiveFallbackNode`, `ParallelNode`; decorators `InverterNode`, `RetryNode`,
`RepeatNode`, `TimeoutNode`, `ForceResultNode`; leaves `ConditionNode`, `ActionNode`.
Children are owned by `std::unique_ptr`, built once at `load_spec`; composites pre-size
per-child buffers via `finalize()` so `tick()` performs no heap allocation — honoring the
embedded static-buffer constraint. Each `ActionNode` is assigned a unique handle at build
time so concurrent instances of the same `action_id` are tracked independently.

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
- **Decorators**: exactly one child; `RETRY`/`REPEAT` require `decorator_n ≥ 1`; `TIMEOUT`
  requires `timeout_ms > 0`.
- `ACTION`: each `action_arg_exprs` entry is a valid `expr_nodes` index.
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

Out of scope (deferred): scoped/sub-tree blackboards and port remapping (Gap 8), and BT
authoring in the YAML/WASM toolchain.
