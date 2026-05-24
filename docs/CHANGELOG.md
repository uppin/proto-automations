# Changelog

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
