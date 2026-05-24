# Engine Metrics — Built-in Observability Counters

The engine tracks operational counters (messages processed, triggers fired, state mutations, etc.) and publishes them into the state tree at reserved paths. Automations can reference metrics in trigger conditions via `FIELD_REF` expressions, and external code can watch metric paths or read them directly through the C++ API.

## Metrics Tracked

| ID | Name | Description |
|----|------|-------------|
| 1 | `messages_received` | `on_message` calls (regardless of decode outcome) |
| 2 | `messages_decoded` | Successfully decoded messages |
| 3 | `state_changes` | State tree mutations (set_value, merge_message, SET_STATE actions) |
| 4 | `triggers_fired` | Triggers that passed condition + fire mode + throttle |
| 5 | `trigger_evaluations` | Trigger condition evaluations (regardless of result) |
| 6 | `actions_executed` | Total actions dispatched from fired triggers |
| 7 | `call_handler_count` | CALL_HANDLER actions executed |
| 8 | `emit_message_count` | EMIT_MESSAGE actions executed |
| 9 | `set_state_count` | SET_STATE actions executed |
| 10 | `ticks` | `tick()` calls |
| 11 | `watch_notifications` | Watch callbacks invoked |
| 12 | `spec_loads` | Successful `load_spec` calls |

All counters are `uint64_t`, monotonically increasing until reset.

## Granularity

- **Global metrics** — aggregated across all automations.
- **Per-automation metrics** — isolated per named slot. Only counters relevant to that slot increment (triggers_fired, trigger_evaluations, actions_executed, action-type breakdowns, messages_decoded, state_changes from its SET_STATE actions). Global-only counters (messages_received, ticks, watch_notifications, spec_loads) are not duplicated per-auto.

## State Tree Paths

Reserved root tag: `0xFFFE`

### Global metrics

Path: `{0xFFFE, 1, <field_id>}`

Example: `{0xFFFE, 1, 4}` = global `triggers_fired`

### Per-automation metrics

Path: `{0xFFFE, 2, <name_tag>, <field_id>}`

Where `<name_tag>` is FNV-1a 32-bit hash of the automation name. Queryable via `Engine::automation_metrics_tag(name)`.

Example: `{0xFFFE, 2, fnv1a("lights"), 4}` = "lights" automation's `triggers_fired`

## Sync Mechanism

Metrics accumulate in internal `Metrics` structs (fast increment, no state tree overhead per operation). At both the beginning and end of each `on_message()`, `tick()`, `set_value()`, and `set_values()` call, the engine syncs changed counters to the state tree. This means:

- Triggers see metrics from the **previous** cycle via the start sync.
- External code sees current metrics immediately after the call returns via the end sync.
- Watches on metric paths fire during sync.
- Metric sync writes only changed fields to avoid spurious watch notifications.
- Metric path writes do NOT increment `state_changes` (excluded to prevent circular counting).

## API Surface

### Engine (core)

```cpp
struct Metrics {
    uint64_t messages_received = 0;
    uint64_t messages_decoded = 0;
    uint64_t state_changes = 0;
    uint64_t triggers_fired = 0;
    uint64_t trigger_evaluations = 0;
    uint64_t actions_executed = 0;
    uint64_t call_handler_count = 0;
    uint64_t emit_message_count = 0;
    uint64_t set_state_count = 0;
    uint64_t ticks = 0;
    uint64_t watch_notifications = 0;
    uint64_t spec_loads = 0;

    void reset();
};

namespace metrics_tags {
    constexpr uint32_t kRoot = 0xFFFE;
    constexpr uint32_t kGlobal = 1;
    constexpr uint32_t kPerAuto = 2;
    // Field IDs 1..12 match the Metrics struct order above.
}

class Engine {
    const Metrics& metrics() const;
    const Metrics* automation_metrics(const std::string& name) const;
    void reset_metrics();
    void reset_metrics(const std::string& name);
    static uint32_t automation_metrics_tag(const std::string& name);
};
```

### ProtoAutomations (Arduino facade)

```cpp
class ProtoAutomations {
    const proto_automations::Metrics& metrics() const;
    const proto_automations::Metrics* automation_metrics(const char* name) const;
    void reset_metrics();
    void reset_metrics(const char* name);
};
```

## Behavior

- **Pause/resume**: paused automations do not increment their per-auto trigger/action counters. Global counters still increment for non-paused work.
- **Unload**: removes the per-auto metrics entry and clears its state tree paths.
- **Hot reload** (load_spec with existing name): resets that automation's per-auto metrics. Increments global `spec_loads`.
- **Reset**: `reset_metrics()` zeros all global and per-auto counters and syncs zeros to state tree. `reset_metrics(name)` zeros only that automation's counters.
- **Expression references**: automations reference metrics via `FIELD_REF` with the reserved path (e.g., `field_path = {0xFFFE, 1, 4}` reads global triggers_fired). No proto schema change needed.
- **Thread safety**: same as the rest of the library (single-threaded, caller synchronizes).
