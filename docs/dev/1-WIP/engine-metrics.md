# Changeset: Engine Metrics

**PRD**: `docs/ft/observability/engine-metrics.md`
**Branch**: `nervous-ornament`

## Checklist

- [x] Create/update PRD documentation
- [x] Create changeset
- [x] Write acceptance tests
- [x] Write unit tests
- [x] Implement `Metrics` struct and `metrics_tags` constants (`metrics.hpp`)
- [x] Add `Metrics` tracking to `Engine` (global + per-auto)
- [x] Pass `Metrics*` to `TriggerDispatcher::dispatch` for trigger/action counting
- [x] Add watch notification counting (wrap in `Engine::watch`)
- [x] Implement state tree sync (`sync_metrics` private method)
- [x] Implement `reset_metrics` (global and per-auto)
- [x] Clean up per-auto metrics on `unload`
- [x] Reset per-auto metrics on hot reload
- [x] Wire `ProtoAutomations` facade passthrough
- [x] Update `CMakeLists.txt` if new source files added
- [x] Update CLAUDE.md if API documentation needs refreshing

## Files to create

| File | Purpose |
|------|---------|
| `lib/proto_automations/core/include/proto_automations/metrics.hpp` | `Metrics` struct, `metrics_tags` constants, FNV-1a hash |
| `test_host/tests/test_metrics.cpp` | All metrics tests |

## Files to modify

| File | Change |
|------|--------|
| `lib/proto_automations/core/include/proto_automations/engine.hpp` | Add Metrics members, sync method, public API |
| `lib/proto_automations/core/src/engine.cpp` | Instrument on_message/tick/set_value/set_values, sync logic, reset |
| `lib/proto_automations/core/include/proto_automations/trigger_dispatcher.hpp` | dispatch takes `Metrics*` parameter |
| `lib/proto_automations/core/src/trigger_dispatcher.cpp` | Increment trigger/action counters via Metrics* |
| `lib/proto_automations/src/ProtoAutomations.h` | Facade methods |
| `lib/proto_automations/src/ProtoAutomations.cpp` | Facade implementations |
| `test_host/CMakeLists.txt` | Register test_metrics.cpp |

## Design decisions

### Metrics accumulation vs sync

Counters increment in-memory (zero-cost per operation). State tree sync happens at both the start and end of each Engine entry point (on_message, tick, set_value, set_values). Start sync ensures triggers see previous metrics via FIELD_REF; end sync ensures external code sees current metrics immediately. Only changed values are written. Metric path writes do not count as `state_changes`.

### TriggerDispatcher interface change

`dispatch(...)` gains a `Metrics* global_metrics, Metrics* auto_metrics` pair. Both nullable. This is the lowest-friction way to instrument trigger/action counting without TriggerDispatcher owning metrics state.

### Per-automation identification in state tree

FNV-1a 32-bit hash of the automation name as the path tag. Static helper `Engine::automation_metrics_tag(name)` lets callers compute the tag. Hash collisions are theoretically possible but negligible for realistic automation names.

### Watch notification counting

`Engine::watch()` wraps the user callback to increment `watch_notifications` before forwarding. This counts notifications through the Engine API only (direct `StateTree::watch` via `engine.state()` is not wrapped — that's reaching into internals).

## Acceptance tests

1. Global metrics increment across a full on_message → trigger → action cycle
2. Per-automation metrics are isolated between two loaded automations
3. Metrics appear at reserved state tree paths with correct values
4. Automation can reference global metric in a trigger condition (FIELD_REF)
5. Watch on a metric path fires when the metric changes
6. reset_metrics zeros all counters and state tree values
7. Unloading an automation removes its per-auto metrics from state tree
8. Paused automation does not increment its per-auto trigger counters

## Unit tests

1. Metrics struct initializes to zero and reset() works
2. messages_received increments on every on_message call
3. messages_decoded increments only on successful decode
4. state_changes increments on set_value, set_values, merge_message, and SET_STATE
5. state_changes does NOT increment from metric sync writes
6. triggers_fired increments only when trigger fires (passes condition + mode + throttle)
7. trigger_evaluations increments for every condition eval regardless of result
8. actions_executed counts each action in a fired trigger
9. call_handler_count, emit_message_count, set_state_count track per-type correctly
10. ticks increments on each tick() call
11. watch_notifications increments for each watch callback invocation
12. spec_loads increments on successful load_spec
13. Per-auto metrics track only their automation's activity
14. Per-auto metrics reset on hot reload (same name load_spec)
15. Per-auto metrics removed on unload
16. automation_metrics_tag produces deterministic hash
17. sync_metrics writes only changed values (no spurious watch callbacks)
18. Metric paths do not collide with user state paths (tag 0xFFFE reserved)
