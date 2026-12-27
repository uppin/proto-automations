# Changelog

## 2026-12-27 — Bazel replaces CMake

Host tests, the WASM module, the spec generators and the classic ESP32 firmware build with Bazel and compilers pinned in `MODULE.bazel`.

- **Toolchains** — [bazel-cc-hermetic](https://github.com/mantasindrasius/bazel-cc-hermetic): gcc 14 on Linux x86_64, zig on macOS, Emscripten 7.0.5 for WASM (was 3.1.57), Espressif gcc 8.4 for the ESP32
- **WASM** — `scripts/build_wasm.sh` writes `wasm/dist/`; `HEAPU8` is now exported explicitly, because Emscripten no longer does it by default
- **Firmware** — `//example:firmware` for the WEMOS D1 MINI ESP32 (Arduino core 2.0.14). S2, C6 and `demo_heltec` (S3) stay on PlatformIO
- **Dev tooling** — `asan`, `coverage` and `profile` configs in `.bazelrc` replace the `PA_*` CMake options; the scripts keep their arguments
- **Catch2** — 3.9.1 (was 3.5.2), which loads in Bazel 9
- **CI** — `ci.yml` replaces `wasm-compiler.yml`, runs on every PR, and adds sanitizers and the firmware

**Files removed**: `test_host/CMakeLists.txt`, `wasm/CMakeLists.txt`

## 2026-06-16 — Behavior Tree Runtime: status-driven hierarchical control (core)

A behavior-tree execution layer complementing the flat reactive `Trigger` model — the foundation for autonomous-drone arbitration (reactive priority trees that preempt a running maneuver when a higher-priority safety guard fires). Covers Gaps 1 (tri-state status), 2 (composites), 3 (action lifecycle) & 7 (decorators) from the [gap analysis](dev/1-WIP/behavior-trees-gap-analysis.md).

- **`NodeStatus` + `IActionRuntime`** (`action_runtime.hpp`) — `kSuccess`/`kFailure`/`kRunning`; port for cancellable, multi-tick action leaves with a start → tick → halt lifecycle keyed by a per-instance handle, plus an out-result the engine writes to the blackboard
- **`BehaviorNode` hierarchy** (`behavior_tree.hpp/.cpp`) — composites `SequenceNode` & `FallbackNode` (memory) + `ReactiveSequenceNode` & `ReactiveFallbackNode` (per-tick re-check) + `ParallelNode` (M-of-N); decorators `InverterNode`, `RetryNode`, `RepeatNode`, `TimeoutNode`, `ForceResultNode`; `ConditionNode` reuses the existing `ExprEvaluator`/expr pool; `ActionNode` evaluates `action_arg_exprs` per tick and writes its result to `result_path`
- **Reactive preemption** — when a reactive composite resolves at child *i*, lower-priority running children (*i+1…*) are halted (`halt_children(from)`), bounded one-tick latency
- **Wire schema** — additive `BtNodeKind` (composites + decorators), `BtNode`, `BehaviorTree`, and `AutomationSpec.behavior_trees` (field 7); no existing wire-format constants changed
- **`validate_behavior_tree`** — shared by `build_tree` and `LoadedSpec::validate` (root/child bounds, childless leaves, decorator single-child + params, parallel thresholds, action arg-expr bounds, single-parent acyclic shape)
- **Engine integration** — per-`Slot` trees built on `load_spec`, ticked in `process_tick` after derived values & before triggers (tick cadence only), halted on `unload`/reload; `set_action_runtime(IActionRuntime*)`
- 26 behavior-tree tests (8 acceptance + 18 unit); 232/232 total passing
- Deferred (future gaps): scoped blackboards & port remapping (Gap 8); BT authoring in the YAML/WASM toolchain

**Files added**: `action_runtime.hpp`, `behavior_tree.hpp/.cpp`, `test_behavior_tree.cpp`, `test_behavior_tree_engine.cpp`, `docs/ft/engine/behavior-tree-runtime.md`, `docs/dev/1-WIP/behavior-tree{s-gap-analysis,-runtime-core}.md`
**Files modified**: `proto/automation_spec.proto`/`.options`, generated nanopb, `engine.hpp/cpp`, `loaded_spec.cpp`, `test_helpers.hpp`, `test_host/CMakeLists.txt`, `CLAUDE.md`

## 2026-05-31 — WASM + npm distribution for YAML spec compiler

Browser/Node distribution of the YAML automation spec compiler via Emscripten and a thin C ABI.

- **`pa_compiler.h` / `pa_wasm.cpp`** — `pa_compile`, `pa_decompile`, `pa_free_output` over the C++ compiler library (shared by host ABI tests and WASM)
- **Emscripten build** — `wasm/dist/pa_compiler.wasm` + `pa_compiler.js` (`createPaCompilerModule`)
- **`@proto-automations/compiler`** — `createCompiler()`, sync `compile` / `decompile`, `CompilerError`
- **CI** — `.github/workflows/wasm-compiler.yml` (Catch2 ABI + Vitest)
- **rapidyaml** — `RYML_DEFAULT_CALLBACK_USES_EXCEPTIONS` so parse failures throw instead of abort
- 9 new Catch2 ABI tests; 6 Vitest tests

**Files added**: `wasm/`, `test_host/tests/test_pa_compiler_abi*.cpp`, `.github/workflows/wasm-compiler.yml`
**Files modified**: `test_host/CMakeLists.txt`

## 2026-05-30 — YAML Automation Spec Compiler & Decompiler (core library)

C++17 compiler/decompiler for human-readable YAML automation specs. Derives message IDs and field tag numbers directly from `.proto` files via `google.protobuf.FileDescriptorSet` — no hand-written binding tables.

- **`DescriptorBundle`** — parses `FileDescriptorSet` bytes via raw nanopb stream API; reads `(proto_automations.msg_id)` at MessageOptions field 52000
- **`SpecSource`** — canonical in-memory model; `std::variant`-based `ExprSource` with `unique_ptr` for recursive nodes
- **`parse_yaml` / `emit_yaml`** — rapidyaml-backed YAML I/O; all ExprKinds, action types, named exprs, held_values, `strict: false`
- **`compile`** — `SpecSource + DescriptorBundle → AutomationSpec bytes`; zero string identifiers in output
- **`decompile`** — `AutomationSpec bytes + DescriptorBundle → SpecSource`; auto-detects `strict: false`
- **`proto/proto_automations_options.proto`** — `extend google.protobuf.MessageOptions { optional int32 msg_id = 52000; }`
- **Semantic round-trip**: `compile(decompile(compile(yaml))) == compile(yaml)` byte-for-byte (17 scenarios)
- rapidyaml v0.13.0 vendored (MIT) under `lib/proto_automations/third_party/rapidyaml/`
- 80 new tests across 6 files; 197/197 total passing
- CLI tools (`tools/`) deferred to a follow-up PR

**Files added**: `lib/proto_automations/compiler/`, `lib/proto_automations/third_party/rapidyaml/`, `proto/proto_automations_options.proto`, `test_host/fixtures/`, 6 new test files
**Files modified**: `test_host/CMakeLists.txt`

## 2026-05-24 — Engine Metrics: Built-in Observability Counters

12 operational counters published into the state tree at reserved paths (`0xFFFE`). Automations can reference metrics in trigger conditions via `FIELD_REF`; external code can watch metric paths.

- Global metrics (aggregated) and per-automation metrics (isolated per slot)
- State tree paths: `{0xFFFE, 1, field_id}` global; `{0xFFFE, 2, name_tag, field_id}` per-auto
- FNV-1a 32-bit hash of automation name as `name_tag`; queryable via `Engine::automation_metrics_tag`
- Counters accumulate in-memory; synced to state tree at start+end of each engine entry point
- Metric writes excluded from `state_changes` counter (no circular counting)
- `reset_metrics()` / `reset_metrics(name)` zeros counters and syncs state tree
- Per-auto metrics removed on `unload`; reset on hot reload
- 35 new tests (8 acceptance + 17 unit + 10 edge cases)

**Files added**: `metrics.hpp`, `test_metrics.cpp`
**Files modified**: `engine.hpp`, `engine.cpp`, `trigger_dispatcher.hpp/cpp`, `ProtoAutomations.h/cpp`

## 2026-05-24 — Task Queue: Decoupled Engine Execution

Engine entry points (`on_message`, `tick`, `set_value`, `set_values`) enqueue `Task` variants into an `ITaskQueue` port and auto-drain.

- `ITaskQueue` port interface with `enqueue`, `dequeue`, `empty` — follows hexagonal pattern
- `InMemoryTaskQueue` default FIFO implementation using `std::deque<Task>`
- `Task = std::variant<MessageTask, SetValueTask, SetValuesTask, TickTask>` — closed set, no heap polymorphism
- `Engine::set_task_queue(ITaskQueue*)` injects custom queue; default is owned by value
- Drain re-entrancy guard: watch callbacks that call `set_value()` enqueue rather than recurse
- Internal mutations (SET_STATE actions, derived values, metrics sync) remain synchronous
- `PA_DEBUG_PRINT` macro for opt-in debug output (`debug.hpp`)
- 18 new tests (5 acceptance + 13 unit)

**Files added**: `task_queue.hpp`, `debug.hpp`, `test_task_queue.cpp`
**Files modified**: `engine.hpp`, `engine.cpp`, `CMakeLists.txt`

## 2026-05-17 — External State API: Value Setting & Path Watches

Added programmatic value setting and path-specific change subscriptions at all API levels.

- `Engine::set_value(path, val)` sets a value and re-evaluates triggers
- `Engine::set_values(assignments)` batches multiple sets before a single trigger pass
- `StateTree::watch(path, fn) → WatchId` registers a callback for changes at an exact path
- `StateTree::unwatch(id)` removes a subscription; safe to call during a callback
- Watches fire on `set_at_path`, `merge_message`, `replace_root_message`, and trigger SET_STATE actions
- `ProtoAutomations` Arduino facade exposes `set_value`, `set_values`, `watch`, `unwatch`
- Removed unused `set_change_sink(ChangeFn)` single-observer API
- Fixed `set_at_path` to report `nullptr` old value when field didn't previously exist
- 16 new tests (7 acceptance + 9 unit)

**Files modified**: `state_tree.hpp/cpp`, `engine.hpp/cpp`, `ProtoAutomations.h/cpp`, `CMakeLists.txt`
**Files added**: `test_external_state_api.cpp`, `test_state_tree_watch.cpp`

## 2026-05-17 — Multi-Engine: Named Automations

Added `Engine` class for running multiple named automations simultaneously with a shared state tree.

- `Engine` manages named slots, each with its own `LoadedSpec`, `Decoder`, `Encoder`, `ExprEvaluator`, and `TriggerDispatcher`
- All automations share one `StateTree`; `SetStateAction` from one automation is visible to all others
- `on_message` broadcasts to all non-paused slots (first successful decode merges into shared tree)
- Lifecycle: `load_spec(name)`, `unload(name)`, `pause(name)`, `resume(name)`
- `StateTree::merge_message` merges top-level fields without replacing the root
- `ProtoAutomations` Arduino facade updated to use `Engine`; legacy `load_spec(data, len, err)` uses default name `"default"`
- 15 new tests (5 acceptance + 10 unit)

**Files added**: `engine.hpp`, `engine.cpp`, `test_engine.cpp`
**Files modified**: `state_tree.hpp/cpp`, `ProtoAutomations.h/cpp`, `CMakeLists.txt`, `example/src/main.cpp`
