# Changeset: HeldValue Bindings — Spec-Driven Derived State

**Date**: 2026-05-24
**PRD**: `docs/ft/state-management/held-value-bindings.md`
**Branch**: `purrfect-robin`

## Summary

Port the HeldValue derived-state primitive from Meshstream into proto-automations core. Introduces the `DerivedValue` abstraction — a base class for engine-managed, read-only state tree leaves computed from source paths. HeldValue is the first concrete type: a time-gated bool latch.

## State A (Current)

- `AutomationSpec` has 5 fields: messages, root_msg_id, expr_nodes, named_exprs, triggers.
- Engine processes incoming messages, evaluates expressions, dispatches triggers.
- No concept of derived/computed values in the state tree.
- StateTree leaves are freely writable via `set_value` / `set_values`.
- Meshstream implements HeldValue as standalone C++ helper outside proto-automations.

## State B (Target)

- `AutomationSpec` gains field 6: `repeated HeldValueBinding held_values`.
- New `DerivedValue` abstract interface for engine-managed computed state.
- `HeldValueRunner : DerivedValue` — time-gated bool latch.
- Engine per-`Slot`: `vector<unique_ptr<DerivedValue>>` + watch IDs for source paths.
- `Engine::tick()` ticks derived values before `run_triggers()`.
- `Engine::set_value` / `set_values` skip writes to derived output paths (protected).
- `LoadedSpec::validate` checks held_value bindings (paths, hold_ms, no self-loops, no duplicate outputs).
- Derived values pause/resume with their owning slot.

## Scope

### Wire format
- Add `HeldValueBinding` message to `automation_spec.proto` (field number 6 in `AutomationSpec`).
- Update `automation_spec.options` for new repeated fields.
- Regenerate nanopb: `./scripts/gen_nanopb.sh`.

### Core types
- `derived_value.hpp` — `DerivedValue` abstract base class.
- `held_value.hpp` / `held_value.cpp` — `HeldValueRunner` implementation.

### Engine integration
- Per-Slot: `derived_values` vector + `derived_watch_ids`.
- `load_spec`: Parse `held_values`, construct runners, register watches on source paths.
- `tick`: Tick derived values before `run_triggers`.
- `set_value` / `set_values`: Skip writes to derived output paths.
- `unload` / slot replace: Unwatch source paths, destroy runners.
- `pause` / `resume`: Skip derived value tick/sync when paused.

### Validation
- `LoadedSpec::validate`: Check source_path non-empty, output_path non-empty, hold_ms > 0, source != output, no duplicate output_paths, max depth 8.

### Tests
- `test_host/tests/test_held_value.cpp` — acceptance + unit + validation tests.

## Acceptance Tests

1. Source held long enough asserts output via engine tick
2. Release after assert deasserts immediately
3. Short press never asserts output
4. Change-driven: hold met by source re-writes without tick
5. External set_value rejected on derived output path
6. Batch set_values skips derived output paths
7. Hot reload replaces held value bindings
8. Paused spec stops held value processing

## Non-Goals

- Meshstream AutomationService / firmware changes (separate follow-up).
- Replacing built-in BLE button pair spec (Meshstream will do after bump).
- Arduino ProtoAutomations facade exposure (optional later).
- RPC / AutomationWire opcodes for held bindings.

## TODO

- [x] Create/update PRD documentation
- [x] Create changeset (this document)
- [x] Create failing acceptance tests
- [x] Run acceptance tests (verify they fail)
- [ ] USER REVIEW — acceptance tests
- [x] TDD Red — write failing unit/integration tests
- [x] TDD Green — implement with quality code
- [ ] Update CLAUDE.md architecture section
- [ ] Update README.md

## Red Phase — Test Results

### Pre-existing failures

None — all existing tests passing (100% pass rate).

### Acceptance tests (new)

| Test | File | Status | Failure reason |
|------|------|--------|----------------|
| HeldValue: source held long enough asserts output via engine | test_host/tests/test_held_value.cpp:60 | FAIL | `held_value.hpp` not found — header not created |
| HeldValue: release after assert deasserts immediately | test_host/tests/test_held_value.cpp:79 | FAIL | same — compile error |
| HeldValue: short press never asserts output | test_host/tests/test_held_value.cpp:99 | FAIL | same |
| HeldValue: change-driven source notification without tick | test_host/tests/test_held_value.cpp:116 | FAIL | same |
| HeldValue: external set_value rejected on derived output path | test_host/tests/test_held_value.cpp:131 | FAIL | same |
| HeldValue: batch set_values skips derived output paths | test_host/tests/test_held_value.cpp:143 | FAIL | same |
| HeldValue: hot reload replaces held value bindings | test_host/tests/test_held_value.cpp:163 | FAIL | same |
| HeldValue: paused spec stops held value processing | test_host/tests/test_held_value.cpp:185 | FAIL | same |

### Unit/integration tests (new)

| Test | File | Status | Failure reason |
|------|------|--------|----------------|
| HeldValueRunner: short press never asserts output | test_host/tests/test_held_value.cpp:208 | FAIL | `held_value.hpp` not found |
| HeldValueRunner: hold long enough asserts output | test_host/tests/test_held_value.cpp:224 | FAIL | same |
| HeldValueRunner: release before hold clears without assert | test_host/tests/test_held_value.cpp:240 | FAIL | same |
| HeldValueRunner: release after assert deasserts immediately | test_host/tests/test_held_value.cpp:253 | FAIL | same |
| HeldValueRunner: source change notifies without tick | test_host/tests/test_held_value.cpp:270 | FAIL | same |
| HeldValueRunner: idempotent output writes | test_host/tests/test_held_value.cpp:283 | FAIL | same |
| HeldValueRunner implements DerivedValue interface | test_host/tests/test_held_value.cpp:303 | FAIL | same |
| Validation: rejects held_value with empty source path | test_host/tests/test_held_value.cpp:315 | FAIL | same + `proto_automations_HeldValueBinding` undefined |
| Validation: rejects held_value with empty output path | test_host/tests/test_held_value.cpp:338 | FAIL | same |
| Validation: rejects held_value with hold_ms == 0 | test_host/tests/test_held_value.cpp:358 | FAIL | same |
| Validation: rejects held_value with source == output | test_host/tests/test_held_value.cpp:381 | FAIL | same |
| Validation: rejects duplicate output paths across bindings | test_host/tests/test_held_value.cpp:402 | FAIL | same |
| Validation: rejects held_value with path depth exceeding max | test_host/tests/test_held_value.cpp:430 | FAIL | same |
| Validation: accepts valid held_value binding | test_host/tests/test_held_value.cpp:454 | FAIL | same |

All 22 tests fail at compile time: `'proto_automations/held_value.hpp' file not found`. After proto update and nanopb regen, further failures will be: `proto_automations_HeldValueBinding` undefined (proto types), `HeldValueRunner` undefined (class not implemented), `DerivedValue` undefined (base class not created).
