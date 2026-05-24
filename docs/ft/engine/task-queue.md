# Task Queue — Decoupled engine execution via queued entry points

Engine entry points (`on_message`, `tick`, `set_value`, `set_values`) enqueue work items into an `ITaskQueue` port instead of executing inline. A drain loop processes queued tasks sequentially, and auto-drain at the end of each entry point preserves existing caller semantics.

## API Surface

### Task Types (core)

```cpp
struct MessageTask {
    std::uint32_t msg_id;
    std::vector<std::uint8_t> payload;
};

struct SetValueTask {
    std::vector<std::uint32_t> path;
    Value val;
};

struct SetValuesTask {
    std::vector<std::pair<std::vector<std::uint32_t>, Value>> assignments;
};

struct TickTask {};

using Task = std::variant<MessageTask, SetValueTask, SetValuesTask, TickTask>;
```

### ITaskQueue Port (core)

```cpp
class ITaskQueue {
public:
    virtual ~ITaskQueue() = default;
    virtual void enqueue(Task task) = 0;
    virtual bool empty() const = 0;
    virtual Task dequeue() = 0;
};
```

### InMemoryTaskQueue (default implementation)

```cpp
class InMemoryTaskQueue : public ITaskQueue {
public:
    void enqueue(Task task) override;
    bool empty() const override;
    Task dequeue() override;
};
```

### Engine (core)

```cpp
void set_task_queue(ITaskQueue* q);
```

Engine creates an internal `InMemoryTaskQueue` by default. `set_task_queue` overrides with a caller-owned implementation. Engine does not own the custom queue's lifetime.

### ProtoAutomations (Arduino facade)

No new API. The facade forwards to Engine, which uses its default `InMemoryTaskQueue`.

## Behavior

- Each public entry point (`on_message`, `tick`, `set_value`, `set_values`) enqueues a corresponding task and calls `drain()`
- `drain()` processes tasks FIFO until the queue is empty
- Tasks enqueued during drain (e.g., from a watch callback calling `set_value()`) are picked up in the same drain loop, after the current task completes
- `drain()` has a re-entrancy guard: if already draining, `drain()` is a no-op (the enqueued task is processed by the outer drain loop)
- Internal `set_at_path()` calls (SET_STATE actions, derived value outputs, metrics sync) remain synchronous — they do not go through the queue

## Behavioral Change: Watch Callback Re-entrancy

Today, a watch callback that calls `Engine::set_value()` executes immediately (nested call stack). With the task queue, `set_value()` enqueues a `SetValueTask`, and the drain re-entrancy guard defers it until after the current task's trigger evaluation completes.

Effect: watch callbacks that relied on immediate re-entrant `set_value()` processing now see deferred execution. The state change happens in the same drain cycle but after the current task finishes.

## Constraints

- FIFO ordering only — no priority support
- In-memory only — no persistence
- No changes to wire format or protobuf schema
- Auto-drain preserves existing caller semantics (call blocks until all work completes)
- `MessageTask` copies the payload bytes (owns the data)
