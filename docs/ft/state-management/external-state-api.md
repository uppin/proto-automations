# External State API — Value Setting & Path Watches

External code (Arduino sketches, host applications) can participate in the state tree as first-class citizens via programmatic value setting and path-specific change subscriptions.

## API Surface

### StateTree (core)

```cpp
using WatchId = std::uint32_t;
using WatchFn = std::function<void(const Value* old_v, const Value& new_v)>;

WatchId watch(const std::vector<std::uint32_t>& path, WatchFn fn);
bool unwatch(WatchId id);
```

### Engine

```cpp
void set_value(const std::vector<std::uint32_t>& path, Value val);
void set_values(std::vector<std::pair<std::vector<std::uint32_t>, Value>> assignments);

WatchId watch(const std::vector<std::uint32_t>& path, StateTree::WatchFn fn);
bool unwatch(WatchId id);
```

`set_value` / `set_values` apply changes then run triggers. `set_values` batches all writes before a single trigger pass.

### ProtoAutomations (Arduino facade)

```cpp
using WatchId = proto_automations::StateTree::WatchId;
using WatchFn = proto_automations::StateTree::WatchFn;

void set_value(const std::vector<uint32_t>& path, proto_automations::Value val);
void set_values(std::vector<std::pair<std::vector<uint32_t>, proto_automations::Value>> assignments);

WatchId watch(const std::vector<uint32_t>& path, WatchFn fn);
bool unwatch(WatchId id);
```

## Behavior

- **Watch dispatch**: all watches whose registered path equals the notification path are invoked.
- **Exact match only**: watching `{3}` does not fire when `{3,5}` changes.
- **Watches fire eagerly**: each `set_at_path` in a batch fires matching watches immediately. Only `run_triggers()` is deferred to end-of-batch.
- **Watch during triggers**: if a trigger's SET_STATE action changes a watched path, the watch fires during trigger dispatch.
- **Unwatch during callback**: safe — uses ID snapshot + re-lookup pattern.
- **Watch ordering**: fires in registration order, but this is not a committed API contract.
- **Thread safety**: same as the rest of the library (single-threaded, caller synchronizes).
