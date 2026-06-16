# Changeset: Behavior Tree Runtime — Core (Gaps 1, 2, 3 & 7)

**PRD:** [behavior-tree-runtime](../../ft/engine/behavior-tree-runtime.md)
**Background:** [behavior-trees-gap-analysis](./behavior-trees-gap-analysis.md)
**Status:** WIP — red phase

## Goal

Deliver the foundation for behavior-tree control as a **full vertical slice**: tri-state
node status (Gap 1), composite nodes incl. memory + reactive variants and Parallel (Gap 2),
the wire schema, and Engine integration — with host tests. Plus the minimal `IActionRuntime`
port (the slice of Gap 3 needed to make action leaves runnable).

## Deltas

### Wire schema — `proto/automation_spec.proto` (+ `.options`)
- New `enum BtNodeKind`, `message BtNode`, `message BehaviorTree`.
- New `AutomationSpec.behavior_trees = 7` (additive; no existing constants change).
- `.options`: `BtNode.child_indices`, `BtNode.action_args`, `BehaviorTree.nodes`,
  `AutomationSpec.behavior_trees` → `FT_POINTER` (matches `ExprNode.child_indices` precedent).
- Regenerate via `./scripts/gen_nanopb.sh` (preserve `PB_FIELD_32BIT`).

### C++ core — new files
- `core/include/proto_automations/action_runtime.hpp` — `NodeStatus`, `IActionRuntime`.
- `core/include/proto_automations/behavior_tree.hpp` — `BtContext`, `BehaviorNode`,
  composite/leaf classes, `BehaviorTreeRunner`, `build_tree`.
- `core/src/behavior_tree.cpp` — node implementations + builder.

### Engine integration — `engine.hpp` / `engine.cpp`
- `Slot` gains `std::vector<std::unique_ptr<BehaviorTreeRunner>> trees;`.
- `set_action_runtime(IActionRuntime*)`; `IActionRuntime* actions_ = nullptr;`.
- `process_tick()`: derived values → tick non-paused slots' trees → triggers.
- `unload` / reload: halt trees before destroy/rebuild. `pause` preserves tree state.

### Validation — `loaded_spec.cpp`
- `behavior_trees` structural validation (indices, leaf/composite rules, parallel
  thresholds, single-parent + acyclic). Rejections return `kValidateFailed`.

### Tests
- `test_host/tests/test_helpers.hpp` — add `FakeActionRuntime` (scriptable per-`action_id`
  status; records `halt_action` calls).
- `test_host/tests/test_behavior_tree.cpp` — node-level unit tests against scripted stubs.
- `test_host/tests/test_behavior_tree_engine.cpp` — acceptance/integration via wire specs.
- `test_host/CMakeLists.txt` — register `behavior_tree.cpp` in `proto_automations_core`;
  add both test files to `unit_tests`.

## Acceptance tests (`test_behavior_tree_engine.cpp`)

1. Reactive root preempts a running action when a higher-priority guard fires (halts the
   preempted action via `halt_action`).
2. Memory sequence resumes a multi-step mission across ticks (completed step not re-ticked).
3. Condition leaf reuses the existing expression DAG (status tracks a `StateTree` field).
4. Parallel aborts siblings when the failure threshold is met (halts unfinished children).
5. Unload halts in-flight actions.
6. Wire round-trip + validation: well-formed `behavior_trees` spec → `kOk`; bad child index
   and `success_threshold > child_count` → `kValidateFailed`.

## Unit tests (`test_behavior_tree.cpp`)

7. `NodeStatus` / `BehaviorNode` tick + halt contract.
8. Sequence (memory): all-success; first-failure halts; running cursor retained; resume;
   reset after completion.
9. ReactiveSequence: re-tick from child 0; prior child flip to FAILURE halts running child.
10. Fallback (memory): first-success; all-fail; running cursor.
11. ReactiveFallback: higher-priority child flip to SUCCESS halts the lower running child.
12. Parallel: success/failure thresholds; halts unfinished on resolution; remembers
    completed children within a run.
13. ConditionNode: true→SUCCESS, false→FAILURE, never RUNNING.
14. ActionNode: forwards to `IActionRuntime`; `halt()` calls `halt_action` only when running;
    idempotent.
15. Nested halt propagation reaches the deepest running leaf.
16. Empty-composite edges: Sequence/Parallel→SUCCESS; Fallback→FAILURE.
17. Builder/validation: rejects out-of-range index, cycle, multi-parent, parallel threshold
    > child count; accepts well-formed pool.

## TODO

- [x] Create/update PRD (`docs/ft/engine/behavior-tree-runtime.md`)
- [x] Create changeset (this file)
- [x] Save gap analysis (`docs/dev/1-WIP/behavior-trees-gap-analysis.md`)
- [x] Add schema (`BtNode`/`BehaviorTree`/`BtNodeKind` + `AutomationSpec` field 7); regen nanopb
- [x] Write acceptance tests (`test_behavior_tree_engine.cpp`) — user review gate passed
- [x] Write unit tests (`test_behavior_tree.cpp` + `FakeActionRuntime`)
- [x] Register tests + `behavior_tree.cpp` in CMake; confirm all new tests FAIL correctly
- [x] `/green` — implemented node tick/halt logic, `build_tree` + validation, Engine wiring

### Result

**All 223 test cases pass (897 assertions).** Implemented: all node tick/halt semantics,
`validate_behavior_tree` (shared by `build_tree` and `LoadedSpec::validate`), and Engine
wiring (build trees on `load_spec`, tick in `process_tick` after derived values & before
triggers, halt on `unload`/reload).

### Extension — Gaps 3 & 7 (same PR)

Added after the initial Gap 1+2 slice, on the same branch:

- **Gap 3 — action lifecycle / args / results**: `IActionRuntime` evolved to
  `start_action` / `tick_action` / `halt_action`, each keyed by a per-instance `handle`
  (build_tree assigns a unique handle per `ActionNode`, so concurrent instances of one
  `action_id` are distinct). `ActionNode` evaluates `action_arg_exprs` (expr-pool indices)
  against the blackboard each tick and writes the runtime's result to `result_path` on
  success. Static `action_args` (field 5) removed — constants are expressible as `CONST`
  expr nodes; field reserved.
- **Gap 7 — decorators**: `InverterNode`, `RetryNode(n)`, `RepeatNode(n)`,
  `TimeoutNode(ms)`, `ForceResultNode` (FORCE_SUCCESS/FAILURE). New `BtNodeKind` values
  7–12 and `BtNode` fields `decorator_n`/`timeout_ms`; validated as single-child with
  required params.
- +9 tests (2 acceptance, 7 unit) → **232/232 passing**.

### Technical decisions

- **Reactive preemption** is `halt_children(from_index+1)`: when a reactive composite resolves
  at child *i* (SUCCESS for Fallback, RUNNING for either), lower-priority children (*i+1…*)
  that were running are halted — bounded one-tick latency, the drone safety mechanism.
- **Shared validator**: cycle/multi-parent/threshold checks live once in
  `validate_behavior_tree`; `LoadedSpec::validate` calls it with the real `expr_nodes_count`
  (bounds-checks `condition_root`), while `build_tree` calls it structurally so direct callers
  stay safe.
- **Test-helper fix**: `alloc_nodes` in `test_behavior_tree_engine.cpp` set `nodes_count` but
  never assigned `bt.nodes`. Harmless in red (no BT validation/ticking), but the green
  `validate` correctly rejected the resulting `{count=N, ptr=null}` pool. Fixed the helper to
  wire the pointer — the implementation behavior was correct.

## Out of scope (future)

Rich action lifecycle / expression-evaluated args (Gap 3), decorators (Gap 7), scoped
blackboards & port remapping (Gap 8), structured action results (Gap 9), BT authoring in
the YAML/WASM toolchain.
