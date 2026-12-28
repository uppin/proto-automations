# YAML Automation Spec Compiler & Decompiler

A C++ YAML → `AutomationSpec` compiler (and reverse decompiler) that runs identically on the host and as a WASM binary. It derives all message IDs and field tag numbers directly from the user's `.proto` files, eliminating hand-written binding tables.

## Problem

Authoring an `AutomationSpec` today requires writing C++ that manipulates nanopb structs directly (e.g. `tools/write_demo_spec.cpp`). The TypeScript stack in `serial-comm/ts/src/automation/` proved a human-readable YAML format works well, but that implementation:

1. Lives outside `proto-automations` — not available to C++ consumers.
2. Requires manually-supplied `Bindings` (name → tag number maps) — error-prone and duplicates information already in `.proto` files.
3. Had no WASM target — addressed by `wasm/` + `@proto-automations/compiler` (host CLI in `tools/`).

## Solution

A new `lib/proto_automations/compiler/` library that:

- Parses the YAML format (same grammar as the TS implementation).
- Accepts a `google.protobuf.FileDescriptorSet` (produced by `protoc --descriptor_set_out=…`) to derive message IDs and field tags automatically.
- Compiles YAML → `AutomationSpec` binary bytes (ready for `Engine::load_spec`).
- Decompiles `AutomationSpec` binary bytes → YAML text (for inspection, editing, round-tripping).
- Builds for host (CLI tools) and WASM (browser editor) from the same source — zero conditional code paths.

## Custom `msg_id` Annotation

Proto messages used as automation root or emit targets must declare their integer ID via a custom option:

```proto
syntax = "proto3";
package myapp;
import "proto_automations_options.proto";

message SensorState {
  option (proto_automations.msg_id) = 42;
  double temperature = 1;
  bool   active      = 2;
}
```

`proto_automations_options.proto` (shipped with this library):

```proto
syntax = "proto2";
package proto_automations;
import "google/protobuf/descriptor.proto";
extend google.protobuf.MessageOptions {
  optional int32 msg_id = 52000;
}
```

The compiler reads the `msg_id` extension from `MessageOptions` in the descriptor set. Only messages actually referenced from the YAML spec need the annotation; unannotated messages in the same `.proto` files are silently ignored unless referenced.

## YAML Format

Identical to the TS implementation in `serial-comm/ts/src/automation/`. Key differences enabled by auto-derived bindings:

- Field tags and message IDs are always written as **symbolic names** (no raw integers needed in normal usage).
- `kind:` on field declarations is **optional** — omit to infer from the `.proto` type.
- `strict:` defaults to `true`. Set `strict: false` for specs that reference state-tree paths not declared in any loaded `.proto` (e.g. synthetic paths written via `Engine::set_value`).

### Minimal example

```yaml
messages:
  - id: ButtonMsg
    fields:
      - { tag: pressed }   # kind inferred from .proto (bool)
root: ButtonMsg

triggers:
  - when: { rising: pressed }
    do:
      - call: on_button_press
```

Compile:

```sh
protoc --proto_path=. --descriptor_set_out=button.descset --include_imports button.proto
proto_automations_compile --descriptor-set button.descset --in button.yaml --out button.pb
```

Decompile:

```sh
proto_automations_decompile --descriptor-set button.descset --in button.pb
```

### Full expression grammar (same as TS)

| Form | Meaning |
|---|---|
| `"field_name"` | `FIELD_REF` — read field at this dotted path |
| `{ field: "path" }` | Explicit `FIELD_REF` (when name clashes with a keyword) |
| `{ ref: "name" }` | `NAMED_REF` — reference a named expression |
| `42` | `CONST int64` |
| `{ double: 3.14 }` | `CONST double` |
| `{ uint: 18446744073709551615 }` | `CONST uint64` |
| `{ bool: true }` | `CONST bool` |
| `{ string: "hello" }` | `CONST string` |
| `{ eq: [lhs, rhs] }` | `CMP EQ` |
| `{ gt: [lhs, rhs] }` | `CMP GT` (ne, lt, le, ge also available) |
| `{ and: [a, b, ...] }` | `LOGIC AND` (2+ children) |
| `{ or: [a, b, ...] }` | `LOGIC OR` (2+ children) |
| `{ not: expr }` | `LOGIC NOT` |
| `{ add: [lhs, rhs] }` | `ARITH ADD` (sub, mul, div, mod also available) |
| `{ rising: expr }` | `EDGE RISING` |
| `{ falling: expr }` | `EDGE FALLING` |
| `{ changed: expr }` | `EDGE CHANGED` |
| `{ held: expr, for_ms: 1000 }` | `FOR_DURATION` |
| `{ window: expr, ms: 60000, agg: avg }` | `WINDOW` (min/max/avg/count/sum) |

### Actions

```yaml
do:
  - call: handler_name               # CallHandlerAction
    args: [{ bool: true }, { int: 3 }]

  - emit:                            # EmitMessageAction
      message: MsgType
      assigns:
        - { path: field_name, value: { int: 7 } }

  - set:                             # SetStateAction
      path: field_name
      value: { not: field_name }
```

### Named expressions

```yaml
named:
  too_hot: { gt: [temperature, { double: 35.0 }] }

triggers:
  - when: { ref: too_hot }           # shares evaluator state
    do: [{ call: fan_on }]
  - when: { ref: too_hot }           # same NAMED_REF node
    do: [{ call: alert }]
```

YAML anchors (`&anchor` / `*anchor`) are also supported — they inline a copy of the sub-tree at each use site (distinct `ExprNode` indices; no shared evaluator state).

## Round-trip Guarantee

`compile(YAML)` == `compile(decompile(compile(YAML)))` — compiled `AutomationSpec` bytes are byte-identical after one round-trip. Source formatting, comments, and YAML anchors are not preserved.

## API Surface

### C++ library

```cpp
#include <proto_automations/compiler/descriptor_bundle.hpp>
#include <proto_automations/compiler/yaml_io.hpp>
#include <proto_automations/compiler/compile.hpp>
#include <proto_automations/compiler/decompile.hpp>

using namespace proto_automations::compiler;

// Load descriptor set (output of protoc --descriptor_set_out)
auto bundle = DescriptorBundle::from_bytes(descset_bytes, descset_len);

// Compile
auto result = compile(parse_yaml(yaml_text), bundle);
// result.bytes → ready for Engine::load_spec
// result.error → non-empty string if compilation failed

// Decompile
auto dr = decompile(spec_bytes, spec_len, bundle);
// dr.yaml  → human-readable YAML text
// dr.error → non-empty string if decompilation failed
```

### WASM C ABI

Declared in `wasm/include/pa_compiler.h`. Implemented in `wasm/src/pa_wasm.cpp`.

```c
// Returns nullptr on success; non-null error string on failure (must be freed with pa_free_output).
// On success, *out is malloc'd; caller must free with pa_free_output.
const char* pa_compile(const uint8_t* descset, size_t descset_len,
                       const char*    yaml,     size_t yaml_len,
                       uint8_t**      out,      size_t* out_len);

const char* pa_decompile(const uint8_t* descset, size_t descset_len,
                         const uint8_t* spec,    size_t spec_len,
                         char**         out,     size_t* out_len);

// Free any pointer allocated by pa_compile / pa_decompile (including error strings).
void pa_free_output(void* ptr);
```

### JavaScript module (npm)

Package: `@proto-automations/compiler`

```ts
import { createCompiler } from '@proto-automations/compiler';

const compiler = await createCompiler(); // loads WASM, returns ready instance

// compile: YAML text + FileDescriptorSet bytes → AutomationSpec bytes
const specBytes: Uint8Array = compiler.compile(descsetBytes, yamlText);

// decompile: AutomationSpec bytes + FileDescriptorSet bytes → YAML text
const yaml: string = compiler.decompile(descsetBytes, specBytes);
```

Throws `CompilerError` (with `.message`) on failure. `createCompiler()` resolves once the WASM module is initialised; subsequent calls to `compile` / `decompile` are synchronous.

### CLI

```
proto_automations_compile   --descriptor-set <path> [--in <yaml>]  [--out <pb>]
proto_automations_decompile --descriptor-set <path> [--in <pb>]    [--out <yaml>]
```

`--in`/`--out` default to stdin/stdout when omitted.

## Distribution

| Target | Status | Output | Location |
|--------|--------|--------|----------|
| C++ core + host tests | Shipped | `lib/proto_automations/compiler/` | Bazel via `test_host/` |
| C ABI + host ABI tests | Shipped | `pa_compile`, `pa_decompile`, `pa_free_output` | `wasm/include/pa_compiler.h`, `wasm/src/pa_wasm.cpp` |
| WASM + JS glue | Shipped | `pa_compiler.wasm`, `pa_compiler.js` | `wasm/dist/` (build artifact, not committed) |
| npm package | Shipped | `@proto-automations/compiler` | `wasm/` (`package.json`) |
| Host CLI | Shipped | `proto_automations_compile`, `proto_automations_decompile` | `//tools:proto_automations_compile`, `//tools:proto_automations_decompile` |

The WASM build uses the Emscripten toolchain. The CLI and WASM builds share
`lib/proto_automations/compiler/` and `wasm/src/pa_wasm.cpp` with no conditional code paths.

Host Catch2 ABI tests link `pa_wasm.cpp` natively (same translation unit as WASM).
CI: `.github/workflows/ci.yml` runs the host tests and Vitest against an Emscripten build.

## Build

### Host ABI tests

```sh
bazel test //test_host/...
# Links pa_wasm.cpp for C ABI coverage (206+ tests including [abi] tag)
```

### Host CLI

```sh
bazel build //tools:proto_automations_compile //tools:proto_automations_decompile
bazel-bin/tools/proto_automations_compile --descriptor-set button.descset --in button.yaml --out button.pb
```

An invalid spec exits non-zero with the compiler's message on stderr. Tests: `//tools:cli_test`.

From another Bazel module the same targets are used in a genrule; see the README and `examples/bzlmod_consumer/`.

### WASM (Emscripten)

```sh
./scripts/build_wasm.sh   # downloads the pinned Emscripten
# Produces: wasm/dist/pa_compiler.wasm
#           wasm/dist/pa_compiler.js

cd wasm && npm ci && npm test   # Vitest (requires dist/ from the build above)
```

## Error Model

All errors surface as a `CompileError` exception (C++) / non-null return string (C ABI) / non-zero exit code (CLI) / thrown `CompilerError` (JS) with a human-readable message. Where possible, line and column numbers are included (YAML parse errors always include position; semantic errors include the path/key that triggered them).

## Constraints

- `lib/proto_automations/compiler/` must not be included in Arduino/embedded builds — it depends on YAML parsing and `FileDescriptorSet` decoding (not available on embedded targets).
- `lib/proto_automations/core/` is unchanged.
- `proto/automation_spec.proto` wire format is unchanged.
- Memory: host and WASM builds may use heap freely; the compiler is not a hot path.
- The C ABI (`wasm/src/pa_wasm.cpp`) has no `#ifdef` or platform-conditional code — it compiles identically on host and WASM.
- `pa_free_output` must be used for all pointers allocated by the C ABI (both output bytes and error strings).
