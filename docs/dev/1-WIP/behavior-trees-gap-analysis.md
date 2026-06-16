# Behavior Trees for an Autonomous Drone — Gap Analysis

Analysis of what `proto-automations` provides today versus what a **behavior-tree (BT)
runtime for an autonomous drone** requires, including a comparison to the Node-RED
automation model and a prioritized list of gaps. This is the reference behind the
`behavior-tree-runtime-core` changeset (Gaps 1 & 2).

## Today: a flat reactive ECA engine

The entire behavioral surface is `repeated Trigger` in `AutomationSpec`:

```
condition (ExprNode DAG, boolean) → [Action, ...]   fire_mode: EDGE|LEVEL   min_interval_ms
```

Every non-paused trigger is evaluated **independently** against one shared `StateTree`
on every cycle (`on_message`, `tick`, `set_value`). Actions are **fire-and-forget**:
`CallHandler` (sync bool = handler found), `EmitMessage`, `SetState`.

Parts that already map cleanly to BT concepts:

| BT concept | Existing analog | Fit |
|---|---|---|
| Blackboard | `StateTree` (typed, path-addressed, `watch`/`unwatch`, `merge_message`) | Strong |
| Reactive re-evaluation each tick | Triggers re-run every cycle | Strong |
| Tick source | `tick()` entry point + `ITaskQueue` drain | Good |
| Condition leaf | `ExprNode` DAG (cmp/logic/arith/edge/for_duration/window) | Strong (richer than typical BT conditions) |
| Clock injection | `IClock` port | Strong |
| Rate limiting / cooldown decorator | `min_interval_ms` throttle | Partial |

The missing half is entirely the **control-flow / execution layer**.

## Node-RED comparison — and why BT is the right target

Node-RED is a **push-based dataflow graph**: nodes fire when a `msg` arrives on a wire,
transform it, and forward it (`function`, `switch`, `change`, `delay`, `trigger`, `join`,
`split`, `link`). State lives in node/flow/global **context** stores, separate from the
message flow. Composition is via **subflows** and **link nodes**. It excels at event
pipelines and ETL — which is essentially where the current flat-trigger model already lives
(a `Trigger` ≈ a Node-RED `switch`+`change`).

For an autonomous drone, dataflow is the wrong paradigm, for the same reasons the flat
model hits a ceiling:

- **No arbitration of mutually-exclusive behaviors.** Node-RED and flat triggers fire *all*
  matching paths. A drone cannot simultaneously "continue to waypoint" and "land now."
- **No execution status.** A node never tells its parent "still working."
- **No preemption.** A finished `delay` is not a cancellable in-flight maneuver.

Worth borrowing from Node-RED: the **visual authoring + serialized graph** model (a future
Groot-equivalent on top of the existing YAML/WASM toolchain) — tooling, not runtime.

## Behavior tree model (robotics/drones)

- **Statuses**: `RUNNING` / `SUCCESS` / `FAILURE`. The tree is ticked periodically; `RUNNING`
  propagates up the path to the running leaf without descending elsewhere.
- **Composites**: `Sequence` (AND, left-to-right, stop on first FAILURE), `Fallback`/`Selector`
  (priority OR, stop on first SUCCESS), `Parallel` (M-of-N success / F-of-N failure).
- **Decorators**: Inverter, Retry(N), Repeat(N), Timeout(ms), ForceSuccess/Failure.
- **Leaves**: Condition (synchronous, side-effect-free, SUCCESS/FAILURE only — never RUNNING)
  and Action (`onStart`/`onRunning`/`onHalted` lifecycle, may span ticks).
- **Blackboard**: typed shared store; nodes declare ports remapped to keys for reuse.
- **Memory vs. reactive**: memory composites resume from the RUNNING child; reactive
  re-evaluate from the first child every tick (the mechanism for guard conditions and
  priority preemption). Drone trees are reactive near the root, memory deeper.
- **Halting / preemption**: top-down `halt()` → `onHalted()` cleanup. Preemption is
  **structural** — a ReactiveFallback re-checks a higher-priority (leftmost) child each
  tick; when it flips to SUCCESS, the lower-priority RUNNING action is halted. Latency is
  bounded by one tick.
- **Libraries**: BehaviorTree.CPP (v4: memory Sequence by default, scoped blackboards,
  scripting), py_trees (ROS2), Groot2 (visual editor + live monitor).

**Canonical drone tree**: root `ReactiveFallback` of `(guard Condition → Action)` branches,
ordered highest-priority-left — EMERGENCY → LOW BATTERY → GEOFENCE → GPS DEGRADED →
NORMAL MISSION. Emergency guards are guaranteed re-evaluated every tick; no action can
suppress them. Every preemptable action **must** stabilize the vehicle in `onHalted()`.
The BT runs on a companion computer issuing MAVLink to PX4/ArduPilot (whose firmware
failsafes are the last-resort net below the BT). Behavioral tick rate 10–50 Hz; inner-loop
attitude control (100–400 Hz) stays in firmware, out of BT scope.

## Gap mapping

### A. No analog in the current model

1. **Node status (RUNNING/SUCCESS/FAILURE)** — no status type at all. Actions are
   fire-and-forget; nothing is "in progress" across ticks. The keystone gap. *(Gap 1)*
2. **Multi-tick / long-running actions** — every action completes within one dispatch pass;
   no `onStart/onRunning/onHalted` lifecycle. *(Gap 3)*
3. **Halting / cancellation (`onHalted`)** — no preemption mechanism, no cleanup hook.
   **The critical drone-safety gap.** *(Gaps 1/4)*
4. **Tree/hierarchy** — triggers are a flat array; no parent/child, no subtrees. *(Gap 2)*
5. **Sequence / Fallback / Parallel composites** — no ordered-with-early-exit AND, no
   priority OR, no M-of-N parallel. *(Gap 2)*
6. **Structural priority / preemption** — all triggers evaluate with equal standing; nothing
   to halt. *(Gaps 2/5)*
7. **Decorators** — no Retry/Repeat/Timeout-as-failure/Inverter wrapping an action. *(Gap 7)*
8. **Memory vs. reactive distinction** — no resumable execution state. *(Gaps 2/6)*
9. **Action arguments from evaluated expressions** — `CallHandler`/`Emit` take static
   `ScalarConst` args only. *(Gap 3)*
10. **Self-scheduling timing** — no delay/timeout/watchdog action; the host drives `tick()`.

### B. Partial analog

1. **Blackboard ≈ `StateTree`** — strong, but no scoping/sub-tree namespaces, no port
   remapping, missing-path = false (no absent-vs-false distinction). *(Gap 8)*
2. **Condition leaf ≈ expr DAG** — strong; the gap is purely structural (conditions cannot
   be composed into a tree or used as reactive guards on a running action).
3. **Tick ≈ `Engine::tick()`** — exists, but is a flat "re-evaluate everything" sweep, not a
   hierarchy traversal with status propagation.
4. **Reactive guard ≈ `ForDuration`/`HeldValue`** — these gate a *value*, not the *execution*
   of an action.
5. **Action leaf ≈ `Emit`/`CallHandler`/`SetState`** — effects, not behaviors: instantaneous,
   status-less, non-cancellable.
6. **`NamedExpr` ≈ subtree reuse** — condition reuse only; no ports, no control-flow content,
   no cycle detection.
7. **`pause`/`resume` ≈ branch enable/disable** — coarse (whole-automation), externally driven.

### C. Drone safety/sequencing the flat model cannot satisfy

1. **Preemptive flight-mode switching with clean handoff** — needs priority ordering, an
   active behavior, and `onHalted()` cleanup before handoff. The headline gap.
2. **Guaranteed-evaluated emergency conditions during a long action** — the engine detects
   conditions every pass but has no running operation to abort and no cleanup to run.
3. **Sequenced missions with prerequisite chains** (arm → takeoff → waypoints → land) — needs
   Sequence semantics with cross-tick state and outcome-gated advancement.
4. **Retry / timeout / escalation policies** — needs decorators + action status.
5. **Coordinated parallel monitoring with thresholds** — needs a Parallel node.
6. **Stopping-distance-aware geofence** — depends on a running, preemptable maneuver halted
   cleanly at the boundary.
7. **Hardware-safe cancellation** — `onHalted()` cancelling in-flight actuator goals; a
   safety-critical absence, not a convenience gap.

## Prioritized gaps

| # | Gap | Severity | Status |
|---|-----|----------|--------|
| 1 | Tri-state status (`RUNNING/SUCCESS/FAILURE`) + tick/halt contract | 🔴 keystone | ✅ done |
| 2 | Composite control-flow (Sequence/Fallback/Parallel) | 🔴 foundational | ✅ done |
| 3 | Long-running / async cancellable actions (`onStart/onRunning/onHalted`) | 🔴 | ✅ done |
| 4 | Preemption / halt propagation (`onHalted` cleanup) | 🔴 drone-critical | ✅ done (via 1/2) |
| 5 | Priority arbitration / exclusivity | 🟡 | ✅ done (Fallback) |
| 6 | Memory vs. reactive composites (cross-tick cursor) | 🟡 | ✅ done |
| 7 | Decorators (Inverter/Retry/Repeat/Timeout) | 🟡 | ✅ done |
| 8 | Subtree composition & reuse / port remapping / scoped blackboard | 🟢 | deferred |
| 9 | Structured action results back to blackboard | 🟢 | ✅ done (via 3) |

## Recommended direction

Layer a BT runtime **on top of** the existing engine, reusing the `ExprNode` DAG as the
**Condition-leaf** substrate and `StateTree` as the **Blackboard** — keep `Trigger` for
simple reactive rules; use BTs for arbitrated behavior. Schema additions are **additive**
(new message types + new `AutomationSpec` field tag); existing wire-format constants are
untouched. Build the execution semantics with full test coverage before extending the
authoring toolchain.

**Execution prerequisites, ordered:** tri-state status → composite/decorator executor with
a per-node cursor → async action port with `halt()` → preemption propagation. Gaps 8–9
(scoped blackboards, structured results) follow later.

The `behavior-tree-runtime-core` changeset delivers **Gaps 1 & 2** (plus the minimal
`IActionRuntime` surface from Gap 3 needed to make action leaves runnable).
