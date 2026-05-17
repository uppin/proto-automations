# Changelog

## 2026-05-17 — Multi-Engine: Named Automations

Added `MultiEngine` class for running multiple named automations simultaneously with a shared state tree.

- `MultiEngine` manages named slots, each with its own `LoadedSpec`, `Decoder`, `Encoder`, `ExprEvaluator`, and `TriggerDispatcher`
- All automations share one `StateTree`; `SetStateAction` from one automation is visible to all others
- `on_message` broadcasts to all non-paused slots (first successful decode merges into shared tree)
- Lifecycle: `load_spec(name)`, `unload(name)`, `pause(name)`, `resume(name)`
- `StateTree::merge_message` merges top-level fields without replacing the root
- `ProtoAutomations` Arduino facade updated to use `MultiEngine`; legacy `load_spec(data, len, err)` uses default name `"default"`
- 15 new tests (5 acceptance + 10 unit)

**Files added**: `multi_engine.hpp`, `multi_engine.cpp`, `test_multi_engine.cpp`
**Files modified**: `state_tree.hpp/cpp`, `ProtoAutomations.h/cpp`, `CMakeLists.txt`, `example/src/main.cpp`
