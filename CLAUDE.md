# CLAUDE.md

**Project:** Nanopb-backed protobuf automation engine ("proto-automations") — portable C++17 core with hexagonal architecture for host testing, plus a thin Arduino facade for ESP32.

## Toolchain

| Action | Command | Notes |
|--------|---------|-------|
| Run tests | `bazel test //test_host/...` | Downloads its own compiler |
| Run tests (direct) | `bazel-bin/test_host/unit_tests` | From the repo root, after a build; takes Catch2 arguments |
| Sanitizers | `./scripts/leakcheck.sh` | Linux x86_64 |
| Build WASM | `./scripts/build_wasm.sh` | Writes `wasm/dist/`; then `npm test` in `wasm/` |
| Build firmware | `bazel build //example:firmware` | Classic ESP32 only |
| Regen nanopb stubs | `./scripts/gen_nanopb.sh` | Needs `protoc` + `nanopb` |
| Build example spec | `python3 example/spec/build_example_spec.py` | Regenerate example blob |

One-liner from repo root:

```bash
bazel test //test_host/...
```

## Judgment Boundaries

**NEVER**
- Add fallbacks without explicit developer consent — fallbacks make the system unsafe
- Create code branches in production code that only work in test environment
- Use `--no-verify` flag when committing or pushing
- Commit secrets, tokens, or `.env` files
- Change wire-format constants in `proto/automation_spec.proto` without consent — they are wire-format
- Remove or change `PB_FIELD_32BIT` — nanopb requires it for generated messages
- Dynamically allocate memory after setup in Arduino code — static buffers only (heap fragmentation)
- Reformat existing code — match surrounding style, no retroactive reformatting

**ASK**
- Before adding external dependencies
- Before deleting files
- Before modifying the protobuf schema (`automation_spec.proto`)
- Before changing expression evaluation semantics (evaluator, triggers)
- Before modifying any wire-format or protocol-level behavior

**ALWAYS**
- Challenge the developer's decisions — present alternatives and reasoning
- Developer is in charge of the code — do not replace parts of the system unless consented or requested
- Mark temporary or non-production code with FIXME or TODO annotations
- Clearly mark failing tests or unfinished parts in summaries with visual indicators
- Use `#pragma once` for C++ headers
- Comments only where intent is non-obvious — never narrate what the code does

## Development Flow

The primary feature development workflow is a 3-command flow:

```
/plan-red → /green → /pr-wrap
```

| Command | Phase | What it does |
|---------|-------|--------------|
| `/plan-red` | Planning + Red | Gather requirements → PRD → Changeset → Acceptance tests → Failing unit/integration tests |
| `/green` | Green | Implement production-quality code to make failing tests pass |
| `/pr-wrap` | Validation + PR prep | Validate changes → Validate tests → Production readiness → Code quality → Wrap docs |

For one-shot planning without execution, use `/plan-tdd-one-shot`.

## Layout

| Path | Role |
|------|------|
| `proto/automation_spec.proto` | Wire schema for descriptors + expr pool + triggers |
| `lib/proto_automations/core/` | Portable C++17 core (decoder, encoder, evaluator, engine) |
| `lib/proto_automations/core/include/proto_automations/` | Public headers (ports, value, state_tree, etc.) |
| `lib/proto_automations/core/src/` | Core implementations |
| `lib/proto_automations/generated/` | Nanopb output for `AutomationSpec` |
| `lib/proto_automations/third_party/nanopb/` | Vendored nanopb runtime |
| `lib/proto_automations/src/` | Arduino adapter (`ProtoAutomations.*`) |
| `MODULE.bazel`, `.bazelrc` | Pinned toolchains and archives; `asan`, `coverage`, `profile` configs |
| `test_host/` | Catch2 host tests |
| `example/` | Sample app: Bazel for the classic ESP32, PlatformIO for S2 and C6 |

## Architecture

Hexagonal (ports & adapters) pattern:

1. **Transport** — raw protobuf bytes + message ID
2. **Wire decoder** — dynamic decode with minimal descriptor (not full `descriptor.proto`)
3. **StateTree** — typed `Value` tree of decoded message state; supports `merge_message` for per-field merge without replacing the root; path-specific `watch`/`unwatch` for change notifications
4. **ExprEvaluator** — flat expression DAG (comparisons, logic, arithmetic, edges, ForDuration, window aggregates)
5. **Triggers** — evaluate conditions and dispatch actions
6. **Ports** — `IClock`, `IHandlerRegistry`, `IEmitSink`, `ITaskQueue`, `IActionRuntime` interfaces for testability
7. **Task Queue** — `ITaskQueue` port decouples entry points from processing; `InMemoryTaskQueue` is the default FIFO implementation; entry points enqueue then auto-drain
8. **Behavior Trees** — optional status-driven control layer (`BehaviorNode` tree of Sequence/Fallback/Parallel composites + Condition/Action leaves) that complements the flat `Trigger` model; reuses the expr pool as Condition leaves and `StateTree` as blackboard

### Engine

`Engine` manages multiple named automations sharing one `StateTree`. Each automation is a `Slot` with its own `LoadedSpec`, `Decoder`, `Encoder`, `ExprEvaluator`, and `TriggerDispatcher`. Key semantics:

- **Shared state** — all automations evaluate against one `StateTree`. A `SetStateAction` from one automation is visible to all others.
- **Broadcast** — `on_message` tries each non-paused slot's decoder; first successful decode merges fields into the shared tree, then all non-paused triggers run.
- **Lifecycle** — `load_spec(name, ...)` adds/replaces; `unload(name)` removes; `pause(name)` / `resume(name)` freeze/thaw trigger evaluation and derived value processing while preserving evaluator state (edge slots, duration timers).
- **Overlapping msg_ids** — if two automations define the same `msg_id` with different structures, behavior is undefined (first-decode-wins). Avoid this.
- **External state** — `set_value(path, val)` sets a single value and re-evaluates triggers; `set_values(assignments)` batches multiple sets before a single trigger pass. Writes to derived output paths are silently skipped. Both are available on `Engine` and `ProtoAutomations`.
- **Path watches** — `watch(path, fn) → WatchId` registers a callback for changes at an exact path; `unwatch(id)` removes it. Watches fire on `set_at_path`, `merge_message`, `replace_root_message`, and trigger `SET_STATE` actions. Unwatch during a callback is safe.
- **Derived values** — `DerivedValue` is an abstract base class for engine-managed, read-only state tree leaves computed from source paths. Each `Slot` owns a vector of `DerivedValue` instances created from spec bindings at `load_spec` time. Source paths are watched via `StateTree::watch`; derived values tick before `run_triggers()` so triggers can react to derived state in the same cycle. Output paths are protected from external writes.
- **HeldValue** — `HeldValueRunner : DerivedValue` is a time-gated bool latch. A source path held truthy for `hold_ms` asserts the output; release deasserts immediately. Declared in `AutomationSpec.held_values` (field 6). Idempotent output writes (no state tree churn when value unchanged). Max 8 path depth per binding.

- **Metrics** — `Engine` tracks 12 operational counters (messages received/decoded, state changes, triggers fired/evaluated, actions executed by type, ticks, watch notifications, spec loads). `metrics()` returns global counters; `automation_metrics(name)` returns per-automation counters. Metrics are synced to the state tree at reserved paths under tag `0xFFFE`, so automations can reference them via `FIELD_REF` expressions. `reset_metrics()` zeros all counters and state tree values.
- **Task queue** — entry points (`on_message`, `tick`, `set_value`, `set_values`) enqueue `Task` variants into an `ITaskQueue` port, then auto-drain. Default `InMemoryTaskQueue` (FIFO, in-memory). `set_task_queue(ITaskQueue*)` injects a custom implementation. Drain has a re-entrancy guard: watch callbacks that call `set_value()` enqueue rather than recurse; the task is processed after the current task completes.
- **Behavior trees** — each `Slot` may own `BehaviorTreeRunner` trees built from `AutomationSpec.behavior_trees` at `load_spec`. Tri-state ticking (`NodeStatus` SUCCESS/FAILURE/RUNNING) with memory + reactive composites and a cancellable `IActionRuntime` port (`set_action_runtime`). Trees tick in `process_tick()` (after derived values, before triggers) — `tick()` cadence only; `unload`/reload halts running trees for clean cancellation. Reactive composites preempt lower-priority running children within one tick.
- **Debug output** — define `PA_DEBUG` for `printf`-based debug output, or define `PA_DEBUG_PRINT(fmt, ...)` to route to a custom sink.

The `ProtoAutomations` Arduino facade uses `Engine` internally. The legacy `load_spec(data, len, err)` overload uses the default name `"default"`.

## Documentation Hierarchy

- `docs/ft/` — Product requirements (WHAT) by product area
- `docs/dev/1-WIP/` — Active changesets (implementation deltas)
- `docs/dev/guides/` — Cross-cutting technical guides
