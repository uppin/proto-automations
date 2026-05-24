# Changeset: Task Queue

**PRD**: `docs/ft/engine/task-queue.md`
**Branch**: `gleaming-slip`

## Checklist

- [x] Create/update PRD documentation
- [x] Create changeset
- [x] Write acceptance tests
- [x] Write unit tests
- [x] Implement ITaskQueue port and Task types
- [x] Implement InMemoryTaskQueue
- [x] Refactor Engine to enqueue + drain
- [x] Wire ProtoAutomations facade (no changes needed)
- [x] Update CMakeLists.txt

## Files to create

| File | Purpose |
|------|---------|
| `lib/proto_automations/core/include/proto_automations/task_queue.hpp` | Task variant types, ITaskQueue port, InMemoryTaskQueue |
| `lib/proto_automations/core/include/proto_automations/debug.hpp` | PA_DEBUG_PRINT macro for opt-in debug output |
| `test_host/tests/test_task_queue.cpp` | Tests for ITaskQueue, InMemoryTaskQueue, and Engine integration |

## Files to modify

| File | Change |
|------|--------|
| `lib/proto_automations/core/include/proto_automations/engine.hpp` | Add `set_task_queue()`, `drain()`, `draining_` flag, `InMemoryTaskQueue` member, private `process_*` methods |
| `lib/proto_automations/core/src/engine.cpp` | Refactor entry points to enqueue + drain; extract processing into `process_*` methods |
| `test_host/CMakeLists.txt` | Register `test_task_queue.cpp` |

## Design decisions

### Task as std::variant, not polymorphic hierarchy

`std::variant<MessageTask, SetValueTask, SetValuesTask, TickTask>` avoids heap allocation per task. The set of task types is closed and known at compile time. Fits the embedded-friendly ethos of the project.

### MessageTask copies payload

`MessageTask` owns a `std::vector<uint8_t>` copy of the payload. With auto-drain, the copy is consumed immediately, so the overhead is negligible. Required for correctness if the queue is ever drained asynchronously or persisted.

### Internal mutations stay synchronous

`set_at_path()` calls from SET_STATE actions, derived values, and metrics sync do NOT go through the queue. Only the four public Engine entry points enqueue. This keeps the internal dispatch semantics unchanged and limits the blast radius of the change.

### Re-entrancy guard on drain

`drain()` sets a `draining_` flag. If a watch callback calls `set_value()` → `enqueue()` + `drain()`, the nested `drain()` is a no-op. The outer drain loop picks up the new task after the current one finishes. This eliminates unbounded stack depth from re-entrant watch callbacks.

### Default queue as member, not heap-allocated

Engine owns an `InMemoryTaskQueue default_queue_` by value and points `queue_` at it. No heap allocation, no `unique_ptr`. `set_task_queue(ITaskQueue* q)` overrides the pointer.

## Acceptance tests

1. **Engine processes on_message through task queue** — `test_task_queue.cpp` — verifies that a message decoded and merged via the queue produces identical state and trigger behavior to the pre-queue baseline
2. **Engine processes set_value through task queue** — `test_task_queue.cpp` — verifies that external state set via queue triggers watches and automations correctly
3. **Engine processes tick through task queue** — `test_task_queue.cpp` — verifies that tick via queue drives derived values and triggers
4. **Custom ITaskQueue receives all enqueued tasks** — `test_task_queue.cpp` — spy queue captures task types and ordering from a mixed workload
5. **Watch callback re-entrancy defers via queue** — `test_task_queue.cpp` — watch calls `set_value()` during drain; deferred task runs after current task completes

## Unit tests

1. InMemoryTaskQueue enqueue/dequeue preserves FIFO order
2. InMemoryTaskQueue empty() reflects queue state correctly
3. InMemoryTaskQueue handles all four task types
4. Engine with default queue: on_message triggers handler (regression)
5. Engine with default queue: set_value triggers edge automation (regression)
6. Engine with default queue: set_values batch triggers single automation pass (regression)
7. Engine with default queue: tick advances derived values (regression)
8. Spy queue: on_message enqueues MessageTask with correct payload
9. Spy queue: set_value enqueues SetValueTask with correct path and value
10. Spy queue: set_values enqueues SetValuesTask with correct assignments
11. Spy queue: tick enqueues TickTask
12. Drain re-entrancy guard: nested drain is no-op, outer drain processes all
13. Multiple tasks enqueued during drain are processed in order
14. Engine drain with empty queue is no-op
