# HeldValue Bindings — Spec-Driven Derived State

Derived state bindings declared in `AutomationSpec` that produce computed, read-only values in the `StateTree`. HeldValue is the first binding type: a time-gated bool latch driven by a source path.

## Concepts

### Derived Values

A **derived value** is a state tree leaf whose value is computed by the engine from one or more source paths. Derived values:

- Are **read-only** from external code — `set_value` / `set_values` skip writes to derived output paths.
- Are **managed by the engine** — created on `load_spec`, destroyed on `unload` / replace.
- **Subscribe to source changes** — react immediately when a source path changes in the state tree.
- **Participate in tick** — time-dependent derived values advance on `Engine::tick()`.

### HeldValue Binding

A HeldValue binding connects a bool-like source path to an output path with a hold duration:

| Parameter | Type | Description |
|-----------|------|-------------|
| `source_path` | `repeated uint32` | Path to the bool-like source leaf (`as_bool()`; missing leaf = false) |
| `output_path` | `repeated uint32` | Path where the engine writes the derived bool |
| `hold_ms` | `uint64` | Minimum hold duration in milliseconds |

#### State Machine

| Condition | Output |
|-----------|--------|
| Source falsy | **false** immediately |
| Source truthy for < hold_ms | **false** |
| Source truthy for >= hold_ms | **true** (latched while source truthy) |
| Source returns to falsy after output was true | **false** immediately |

## Wire Format

```protobuf
message HeldValueBinding {
  repeated uint32 source_path = 1;
  repeated uint32 output_path = 2;
  uint64 hold_ms = 3;
}

message AutomationSpec {
  // ... existing fields 1-5 ...
  repeated HeldValueBinding held_values = 6;
}
```

## C++ Core

```cpp
class DerivedValue {
public:
    virtual ~DerivedValue() = default;
    virtual void on_source_changed() = 0;
    virtual void tick(uint64_t now_ms) = 0;
    virtual const std::vector<std::vector<uint32_t>>& source_paths() const = 0;
    virtual const std::vector<uint32_t>& output_path() const = 0;
};

class HeldValueRunner : public DerivedValue {
public:
    HeldValueRunner(StateTree& tree, IClock& clock,
                    std::vector<uint32_t> source_path,
                    std::vector<uint32_t> output_path,
                    uint64_t hold_ms);
    bool output() const;
};
```

## Behavior

- **Change-driven**: On source path change, the binding re-syncs immediately (via watch callback), not waiting for tick.
- **Tick-driven**: `Engine::tick()` advances hold timers for bindings where the source has been truthy without further changes.
- **Tick ordering**: Derived values tick before triggers, so trigger conditions can react to derived state in the same tick.
- **Idempotent writes**: Output is only written to the state tree when the derived bool actually changes.
- **Pause interaction**: Derived values pause when `Engine::pause(name)` is called. No ticking or change processing until resume.
- **Hot reload**: `load_spec` with the same name destroys old derived values and creates new ones from the new spec.
- **Max bindings**: 8 per spec.
- **Output type**: `Value::Bool`.
- **Source interpretation**: `as_bool()` coercion. Missing leaf = false.
- **Protected outputs**: `set_value` / `set_values` silently skip writes to derived output paths.

## Validation

For each `held_values[i]`:

- `source_path` non-empty, max depth 8.
- `output_path` non-empty, max depth 8.
- `source_path` != `output_path` (no self-loop).
- `hold_ms > 0`.
- No duplicate `output_path` across bindings.

## Relationship to FOR_DURATION

Both use time and bool inputs but serve different roles:

| | `FOR_DURATION` | HeldValue |
|---|----------------|-----------|
| Role | Expression node for trigger conditions | Derived state writer (continuous binding) |
| Output | Evaluates true/false at eval time | Writes persistent leaf at output_path |
| Consumers | Triggers | Other triggers, handlers, firmware readers |
