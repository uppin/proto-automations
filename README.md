# proto-automations

Protobuf-first automation runtime for embedded targets (ESP32 / Arduino), with a **pure C++17 core** for host unit tests and a thin **Arduino facade**.

## Architecture

```mermaid
flowchart LR
  subgraph host [Host / firmware]
    T[Transport]
    H[Handlers]
    S[Spec bytes]
  end
  subgraph engine [Core engine]
    D[Wire decoder]
    ST[StateTree]
    EV[ExprEvaluator]
    TR[Triggers]
  end
  T -->|payload + msg id| D
  S -->|AutomationSpec| EV
  D --> ST
  ST --> EV
  EV --> TR
  TR --> H
```

1. **Inbound message** (raw protobuf bytes + message id) is decoded with a **minimal dynamic descriptor** (`MessageDescriptor` / `FieldDescriptor` in [`proto/automation_spec.proto`](proto/automation_spec.proto)), not full `descriptor.proto`.
2. Decoded fields populate a **typed [`Value`](lib/proto_automations/core/include/proto_automations/value.hpp) tree** in [`StateTree`](lib/proto_automations/core/include/proto_automations/state_tree.hpp).
3. **Triggers** evaluate a flat **expression DAG** (`expr_nodes[]`) including comparisons, logic, arithmetic, edges, `ForDuration`, and sliding-window aggregates.
4. Actions call **registered C++ handlers** and/or **emit encoded protobuf** via [`IEmitSink`](lib/proto_automations/core/include/proto_automations/ports.hpp).

## Hot reload

[`Engine::load_spec`](lib/proto_automations/core/include/proto_automations/engine.hpp) decodes a new `AutomationSpec`, validates indices, then atomically replaces the active spec. On decode/validate failure the previous spec remains. **State is reset** on successful reload (no carry-over), matching a simple “replace automation” contract.

## Layout

| Path | Role |
|------|------|
| [`proto/automation_spec.proto`](proto/automation_spec.proto) | Wire schema for descriptors + expr pool + triggers |
| [`lib/proto_automations/core/`](lib/proto_automations/core/) | Portable core (decoder, encoder, evaluator, engine) |
| [`lib/proto_automations/generated/`](lib/proto_automations/generated/) | Nanopb output for `AutomationSpec` only |
| [`lib/proto_automations/third_party/nanopb/`](lib/proto_automations/third_party/nanopb/) | Vendored nanopb runtime for CMake tests |
| [`lib/proto_automations/src/ProtoAutomations.*`](lib/proto_automations/src/) | Arduino adapter (`millis`, handler/`emit` `std::function`) |
| [`test_host/`](test_host/) | CMake + Catch2 host tests |
| [`example/`](example/) | Sample PlatformIO app |

## Host tests

```bash
cd test_host
cmake -B build -S .
cmake --build build
ctest --test-dir build --output-on-failure
./build/unit_tests
```

Uses **Catch2** (via FetchContent) and defines **`PB_FIELD_32BIT`** because generated messages exceed nanopb’s default 64k bound table.

## Regenerating nanopb stubs

Requires `protoc`, `pip install nanopb`, and `protoc-gen-nanopb` on `PATH`:

```bash
./scripts/gen_nanopb.sh
```

## Example firmware

[`example/`](example/) is a PlatformIO project (`lolin_s2_mini`) that:

- Depends on **`nanopb/Nanopb`** and **`lib_extra_dirs = ../lib/proto_automations`**
- Embeds [`example/spec/example_spec.pb`](example/spec/example_spec.pb) (C header via [`example/spec/example_spec.pb.h`](example/spec/example_spec.pb.h))
- Toggles inbound **bool field tag 1** every 4s and triggers `on_enabled_edge` on **rising edge**

Regenerate the blob and header:

```bash
python3 example/spec/build_example_spec.py
```

Alternatively:

```bash
# from repository root; writes example/spec/example_spec.pb
g++ -std=c++17 -I lib/proto_automations/generated -I lib/proto_automations/third_party/nanopb \
  -DPB_FIELD_32BIT tools/write_example_spec.cpp lib/proto_automations/generated/automation_spec.pb.c \
  lib/proto_automations/third_party/nanopb/pb_encode.c lib/proto_automations/third_party/nanopb/pb_common.c \
  -o /tmp/write_example_spec && /tmp/write_example_spec
(cd example/spec && xxd -i example_spec.pb > example_spec.pb.h)
```

## Scope (v1)

- Flat expression pool (no recursive `Expr` messages on the wire).
- Descriptor subset: scalar fields, nesting via `MESSAGE` + `nested_msg_id`, repeated fields.
- Spec constants use [`ScalarConst`](proto/automation_spec.proto) only (no recursive `Value` graph on the wire); runtime state still uses full [`Value`](lib/proto_automations/core/include/proto_automations/value.hpp).
- No persistence of specs; transport is up to the application.

## Non-goals

- Full compatibility with `google.protobuf.FileDescriptorProto`.
- Packed repeated fields, protobuf `map`, `oneof`, enums as first-class automation operands.
