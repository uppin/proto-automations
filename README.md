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
    DV[DerivedValues]
    EV[ExprEvaluator]
    TR[Triggers]
  end
  T -->|payload + msg id| D
  S -->|AutomationSpec| EV
  S -->|held_values| DV
  D --> ST
  ST --> DV
  DV --> ST
  ST --> EV
  EV --> TR
  TR --> H
```

1. **Inbound message** (raw protobuf bytes + message id) is decoded with a **minimal dynamic descriptor** (`MessageDescriptor` / `FieldDescriptor` in [`proto/automation_spec.proto`](proto/automation_spec.proto)), not full `descriptor.proto`.
2. Decoded fields populate a **typed [`Value`](lib/proto_automations/core/include/proto_automations/value.hpp) tree** in [`StateTree`](lib/proto_automations/core/include/proto_automations/state_tree.hpp).
3. **Derived values** ([`DerivedValue`](lib/proto_automations/core/include/proto_automations/derived_value.hpp)) subscribe to source paths in the state tree and write computed, read-only output leaves. See [Derived values](#derived-values) below.
4. **Triggers** evaluate a flat **expression DAG** (`expr_nodes[]`) including comparisons, logic, arithmetic, edges, `ForDuration`, and sliding-window aggregates.
5. Actions call **registered C++ handlers** and/or **emit encoded protobuf** via [`IEmitSink`](lib/proto_automations/core/include/proto_automations/ports.hpp).

## Derived values

[`DerivedValue`](lib/proto_automations/core/include/proto_automations/derived_value.hpp) is an abstract base class for engine-managed, read-only state tree leaves computed from source paths. Derived values are declared in `AutomationSpec`, created on `load_spec`, and destroyed on `unload` or replace. External writes to derived output paths via `set_value` / `set_values` are silently skipped.

### HeldValue

[`HeldValueRunner`](lib/proto_automations/core/include/proto_automations/held_value.hpp) is a time-gated bool latch — the first concrete `DerivedValue` type. A source path held truthy for `hold_ms` asserts the `Bool` output; release deasserts immediately.

```protobuf
message HeldValueBinding {
  repeated uint32 source_path = 1;  // bool-like source (as_bool(); missing = false)
  repeated uint32 output_path = 2;  // engine-written Bool leaf
  uint64 hold_ms = 3;               // minimum hold duration (ms)
}
```

Bindings are declared in `AutomationSpec.held_values` (field 6). On each `Engine::tick()`, derived values advance before triggers, so trigger conditions can react to derived state in the same cycle. Source path changes also sync immediately via `StateTree::watch`.

## Metrics

The engine tracks 12 operational counters and publishes them into the state tree at reserved paths (root tag `0xFFFE`). Automations can reference metrics in trigger conditions via `FIELD_REF`, and external code can watch metric paths or read them directly.

| Counter | Description |
|---|---|
| `messages_received` | `on_message` calls (regardless of decode outcome) |
| `messages_decoded` | Successfully decoded messages |
| `state_changes` | State tree mutations (`set_value`, `merge_message`, `SET_STATE`) |
| `triggers_fired` | Triggers that passed condition + fire mode + throttle |
| `trigger_evaluations` | Trigger condition evaluations (regardless of result) |
| `actions_executed` | Total actions dispatched from fired triggers |
| `call_handler_count` | `CALL_HANDLER` actions executed |
| `emit_message_count` | `EMIT_MESSAGE` actions executed |
| `set_state_count` | `SET_STATE` actions executed |
| `ticks` | `tick()` calls |
| `watch_notifications` | Watch callbacks invoked |
| `spec_loads` | Successful `load_spec` calls |

All counters are `uint64_t`, monotonically increasing until reset. Both global (aggregated across all automations) and per-automation counters are available.

### State tree paths

```
{0xFFFE, 1, <field_id>}             — global counter (field_id 1..12 in table order above)
{0xFFFE, 2, <name_tag>, <field_id>} — per-automation counter
```

`<name_tag>` is the FNV-1a 32-bit hash of the automation name; queryable via `Engine::automation_metrics_tag(name)`.

### API

```cpp
const Metrics& engine.metrics();                          // global snapshot
const Metrics* engine.automation_metrics(name);           // per-automation (nullptr if unknown)
void engine.reset_metrics();                              // zero all counters + sync to state tree
void engine.reset_metrics(name);                          // zero one automation's counters
static uint32_t Engine::automation_metrics_tag(name);     // FNV-1a hash for path construction
```

Metrics accumulate in internal `Metrics` structs (zero state tree overhead per operation). The engine syncs changed counters to the state tree at the start and end of each `on_message`, `tick`, `set_value`, and `set_values` call. Metric path writes never increment `state_changes`.

## Hot reload

[`Engine::load_spec`](lib/proto_automations/core/include/proto_automations/engine.hpp) decodes a new `AutomationSpec`, validates indices, then atomically replaces the active spec. On decode/validate failure the previous spec remains. **State is reset** on successful reload (no carry-over), matching a simple “replace automation” contract. Derived value runners are destroyed and recreated from the new spec.

## Layout

| Path | Role |
|------|------|
| [`proto/automation_spec.proto`](proto/automation_spec.proto) | Wire schema for descriptors + expr pool + triggers |
| [`proto/automation_spec.options`](proto/automation_spec.options) | Nanopb options — `FT_POINTER` for repeated/string/bytes fields |
| [`lib/proto_automations/core/`](lib/proto_automations/core/) | Portable core (decoder, encoder, evaluator, engine, metrics) |
| [`lib/proto_automations/core/include/proto_automations/metrics.hpp`](lib/proto_automations/core/include/proto_automations/metrics.hpp) | `Metrics` struct (12 counters) + `metrics_tags` constants |
| [`lib/proto_automations/compiler/`](lib/proto_automations/compiler/) | YAML compiler/decompiler (host + WASM; not for embedded) |
| [`lib/proto_automations/generated/`](lib/proto_automations/generated/) | Nanopb output for `AutomationSpec` only |
| [`lib/proto_automations/third_party/rapidyaml/`](lib/proto_automations/third_party/rapidyaml/) | Vendored rapidyaml v0.13.0 (MIT) — used by compiler only |
| [`proto/proto_automations_options.proto`](proto/proto_automations_options.proto) | `(proto_automations.msg_id)` MessageOptions extension |
| [`lib/proto_automations/third_party/nanopb/`](lib/proto_automations/third_party/nanopb/) | Vendored nanopb runtime |
| [`lib/proto_automations/src/ProtoAutomations.*`](lib/proto_automations/src/) | Arduino adapter (`millis`, handler/`emit` `std::function`) |
| [`test_host/`](test_host/) | Catch2 host tests |
| [`example/`](example/) | Sample PlatformIO app |

## Host tests

```bash
bazel test //test_host/...
```

[Bazelisk](https://github.com/bazelbuild/bazelisk) is all you need: the compilers (gcc on Linux x86_64, zig on macOS) are pinned in [`MODULE.bazel`](MODULE.bazel) and downloaded through [bazel-cc-hermetic](https://github.com/mantasindrasius/bazel-cc-hermetic).

Uses **Catch2** and defines **`PB_FIELD_32BIT`** and **`PB_ENABLE_MALLOC`** (nanopb dynamic allocation for `FT_POINTER` fields).

## YAML Compiler

`lib/proto_automations/compiler/` compiles human-readable YAML automation specs into `AutomationSpec` bytes and decompiles them back. It derives message IDs and field tag numbers directly from `.proto` files via `google.protobuf.FileDescriptorSet` — no hand-written binding tables.

> **Embedded note**: `lib/proto_automations/compiler/` must not be included in Arduino/embedded builds — it depends on YAML parsing and FileDescriptorSet decoding. Only `lib/proto_automations/core/` and `lib/proto_automations/src/` are for embedded targets.

### `msg_id` annotation

Messages referenced from YAML (as `root:`, `messages[i].id:`, or `emit.message:`) must declare their integer ID:

```proto
syntax = "proto3";
import "proto_automations_options.proto";

message SensorState {
  option (proto_automations.msg_id) = 42;
  double temperature = 1;
  bool   active      = 2;
}
```

`proto_automations_options.proto` (shipped with this library) defines the extension at field 52000.

### C++ API

```cpp
#include <proto_automations/compiler/descriptor_bundle.hpp>
#include <proto_automations/compiler/yaml_io.hpp>
#include <proto_automations/compiler/compile.hpp>
#include <proto_automations/compiler/decompile.hpp>

using namespace proto_automations::compiler;

auto bundle = DescriptorBundle::from_bytes(descset_bytes, descset_len);

// Compile YAML → AutomationSpec bytes
auto result = compile(parse_yaml(yaml_text), bundle);
// result.bytes → ready for Engine::load_spec
// result.error → non-empty if compilation failed

// Decompile AutomationSpec bytes → YAML
auto dr = decompile(spec_bytes, spec_len, bundle);
// dr.yaml  → human-readable YAML text
// dr.error → non-empty if decompilation failed
```

`descset_bytes` is the output of `protoc --descriptor_set_out=foo.descset --include_imports foo.proto`.

### Round-trip guarantee

`compile(yaml) == compile(decompile(compile(yaml)))` — compiled bytes are byte-identical after one decompile + recompile. Source formatting and comments are not preserved.

## Regenerating nanopb stubs

Requires `pip install nanopb`:

```bash
./scripts/gen_nanopb.sh
```

Field allocation types are controlled by [`proto/automation_spec.options`](proto/automation_spec.options) — all repeated, string, and bytes fields use `FT_POINTER` (heap-allocated, unbounded). Singular scalars remain inline.

## Example firmware

[`example/`](example/) is a PlatformIO project (`lolin_s2_mini`) that:

- Depends on **`nanopb/Nanopb`** and **`lib_extra_dirs = ../lib/proto_automations`**
- Embeds [`example/spec/example_spec.pb`](example/spec/example_spec.pb) (C header via [`example/spec/example_spec.pb.h`](example/spec/example_spec.pb.h))
- Toggles inbound **bool field tag 1** every 4s and triggers `on_enabled_edge` on **rising edge**

The classic ESP32 (`esp32_d1_mini`) also builds with Bazel, through [bazel-arduino-framework](https://github.com/mantasindrasius/bazel-arduino-framework), which does not support the S2, S3 and C6 yet:

```bash
bazel build //example:firmware          # bazel-bin/example/firmware.bin
bazel run //example:firmware_upload     # flash it over serial
```

Regenerate the blob and header:

```bash
python3 example/spec/build_example_spec.py
```


## Demo: Heltec ESP32 LoRa

[`demo_heltec/`](demo_heltec/) is a PlatformIO project for the **Heltec WiFi LoRa 32 V3** that demonstrates the automation engine with hardware I/O:

- Pressing the **PRG button** (GPIO0) sends a protobuf message into the engine
- The engine detects the **rising edge** and calls the `on_button_press` handler
- The handler increments a counter displayed on the **built-in SSD1306 OLED**

### Upload

```bash
cd demo_heltec
pio run -t upload
pio device monitor        # optional: watch serial output
```

### Regenerate the automation spec

```bash
python3 demo_heltec/spec/build_demo_spec.py
```

## Scope (v1)

- Flat expression pool (no recursive `Expr` messages on the wire).
- Descriptor subset: scalar fields, nesting via `MESSAGE` + `nested_msg_id`, repeated fields.
- Spec constants use [`ScalarConst`](proto/automation_spec.proto) only (no recursive `Value` graph on the wire); runtime state still uses full [`Value`](lib/proto_automations/core/include/proto_automations/value.hpp).
- No persistence of specs; transport is up to the application.

## Non-goals

- Full compatibility with `google.protobuf.FileDescriptorProto`.
- Packed repeated fields, protobuf `map`, `oneof`, enums as first-class automation operands.

## Using it from another Bazel module

```starlark
bazel_dep(name = "proto_automations", version = "0.0.0")
git_override(
    module_name = "proto_automations",
    remote = "https://github.com/uppin/proto-automations.git",
    commit = "<sha>",
)
```

Register your own C++ toolchains: this module's toolchains and its test, wasm and example dependencies are
`dev_dependency`, so they are not applied to you. The libraries compile as `-std=gnu++17` whatever your
toolchain defaults to. Your own code that includes its headers needs `-std=gnu++17` too (they use `<variant>`).

Depend on `@proto_automations//lib/proto_automations:core` (portable, no Arduino), not `:arduino`, unless you
build the Arduino facade (`:arduino` needs the `esp32_core` archive).

Embed a spec by compiling it at build time with the host CLI. Your `.proto` imports
`proto_automations_options.proto` for `option (proto_automations.msg_id) = N;`:

```starlark
load("@proto_automations//proto:defs.bzl", "proto_automations_descriptor_set")

proto_library(
    name = "relay_proto",
    srcs = ["relay.proto"],
    deps = ["@proto_automations//proto:proto_automations_options_proto"],
)

proto_automations_descriptor_set(name = "relay_descset", proto = ":relay_proto", files = ["relay.proto"])

genrule(
    name = "relay_spec",
    srcs = ["relay.yaml", ":relay_descset"],
    outs = ["relay.pb"],
    cmd = "$(location @proto_automations//tools:proto_automations_compile) " +
          "--descriptor-set $(location :relay_descset) --in $(location relay.yaml) --out $@",
    tools = ["@proto_automations//tools:proto_automations_compile"],
)
```

The descriptor-set rule runs `protoc`; build it from a prebuilt binary rather than from source with `--@protobuf//bazel/toolchains:prefer_prebuilt_protoc` and `--incompatible_enable_proto_toolchain_resolution`.

`examples/bzlmod_consumer/` is a complete module doing this; CI builds and tests it.
