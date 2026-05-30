# Changeset: YAML Automation Spec Compiler & Decompiler

**PRD**: `docs/ft/tooling/yaml-spec-compiler.md`
**Branch**: `steep-quark`

## Checklist

- [x] Create/update PRD documentation
- [x] Create changeset
- [x] Write acceptance tests
- [x] Write unit tests
- [x] Create `proto/proto_automations_options.proto`
- [x] Generate nanopb stubs (DescriptorBundle reads FileDescriptorSet via raw nanopb stream API — no generated stubs needed)
- [x] Implement `DescriptorBundle` (load FileDescriptorSet, resolve names → tags)
- [x] Implement `SpecSource` in-memory model
- [x] Implement `parse_yaml` (YAML text → SpecSource via rapidyaml)
- [x] Implement `emit_yaml` (SpecSource → YAML text)
- [x] Implement `compile` (SpecSource + DescriptorBundle → AutomationSpec bytes)
- [x] Implement `decompile` (AutomationSpec bytes + DescriptorBundle → SpecSource)
- [x] Vendor rapidyaml amalgamation under `lib/proto_automations/third_party/rapidyaml/`
- [x] Add `test_host/CMakeLists.txt` with `proto_automations_compiler` library target + new test sources
- [ ] Add `tools/proto_automations_compile.cpp` CLI
- [ ] Add `tools/proto_automations_decompile.cpp` CLI
- [ ] Add `wasm/CMakeLists.txt` + `wasm/bindings.cpp`
- [ ] Add `wasm/test/roundtrip.mjs` WASM sanity test
- [ ] Update `scripts/gen_nanopb.sh` to document descriptor generation
- [ ] Update `CLAUDE.md` if needed

## Implementation status

**Core library** — complete and tested (197/197 tests pass)

| Component | Status |
|-----------|--------|
| `DescriptorBundle` | ✅ 14 tests passing |
| `parse_yaml` / `emit_yaml` | ✅ integrated into compiler/decompiler tests |
| `compile` | ✅ tested via 22 yaml_compiler tests + 3 acceptance tests + 17 roundtrip tests; TODO: improve RAII cleanup for partially-constructed allocations on throw (`compile.cpp:~632`) |
| `decompile` | ✅ tested via 9 decompiler tests + 17 roundtrip tests |
| `strict: false` detection | ✅ decompiler detects external-state paths and emits `strict: false` |
| Semantic round-trip guarantee | ✅ `compile(decompile(compile(yaml))) == compile(yaml)` for 17 scenarios |
| Field-tag invariant | ✅ all paths are `uint32_t` tags at runtime (5 tests) |
| Acceptance scenarios (A1/A2/A3) | ✅ all 3 passing |

**Remaining** — CLI tools and WASM shims (out of scope for this PR; tracked above)

## Files to create

| File | Purpose |
|------|---------|
| `proto/proto_automations_options.proto` | Defines `(proto_automations.msg_id)` MessageOptions extension |
| `lib/proto_automations/compiler/include/proto_automations/compiler/error.hpp` | `CompileError` with line/column |
| `lib/proto_automations/compiler/include/proto_automations/compiler/spec_source.hpp` | In-memory `SpecSource` model |
| `lib/proto_automations/compiler/include/proto_automations/compiler/descriptor_bundle.hpp` | `DescriptorBundle::from_bytes` |
| `lib/proto_automations/compiler/include/proto_automations/compiler/yaml_io.hpp` | `parse_yaml` / `emit_yaml` |
| `lib/proto_automations/compiler/include/proto_automations/compiler/compile.hpp` | `compile(SpecSource, DescriptorBundle)` |
| `lib/proto_automations/compiler/include/proto_automations/compiler/decompile.hpp` | `decompile(bytes, DescriptorBundle)` |
| `lib/proto_automations/compiler/src/descriptor_bundle.cpp` | DescriptorBundle impl |
| `lib/proto_automations/compiler/src/yaml_io.cpp` | YAML parser + emitter impl |
| `lib/proto_automations/compiler/src/compile.cpp` | Compiler impl |
| `lib/proto_automations/compiler/src/decompile.cpp` | Decompiler impl |
| `lib/proto_automations/compiler/generated/` | nanopb stubs for descriptor.proto subset |
| `lib/proto_automations/third_party/rapidyaml/` | rapidyaml amalgamation |
| `tools/proto_automations_compile.cpp` | CLI compile direction |
| `tools/proto_automations_decompile.cpp` | CLI decompile direction |
| `wasm/CMakeLists.txt` | WASM build |
| `wasm/bindings.cpp` | WASM C ABI shims |
| `wasm/test/roundtrip.mjs` | Node sanity test for WASM |
| `test_host/fixtures/button.proto` | Fixture: single bool field |
| `test_host/fixtures/button.yaml` | Fixture: rising edge trigger |
| `test_host/fixtures/button_descset.h` | Generated descriptor set bytes |
| `test_host/fixtures/sensor_relay.proto` | Fixture: multi-field sensor spec |
| `test_host/fixtures/sensor_relay.yaml` | Fixture: named exprs + LEVEL triggers |
| `test_host/fixtures/sensor_relay_descset.h` | Generated descriptor set bytes |
| `test_host/fixtures/ble_pairing.proto` | Fixture: strict:false external state |
| `test_host/fixtures/ble_pairing.yaml` | Fixture: held + set_state |
| `test_host/fixtures/ble_pairing_descset.h` | Generated descriptor set bytes |
| `test_host/tests/test_descriptor_bundle.cpp` | Unit tests: DescriptorBundle loading |
| `test_host/tests/test_yaml_compiler.cpp` | Unit tests: compile direction |
| `test_host/tests/test_yaml_decompiler.cpp` | Unit tests: decompile direction |
| `test_host/tests/test_yaml_compiler_acceptance.cpp` | Acceptance tests (3 scenarios) |
| `test_host/tests/test_yaml_roundtrip.cpp` | Round-trip property table |
| `test_host/tests/test_field_tags_in_paths.cpp` | Invariant guard: all paths are uint32 tags |

## Files to modify

| File | Change |
|------|--------|
| `test_host/CMakeLists.txt` | Add `proto_automations_compiler` target; register new test sources |
| `scripts/gen_nanopb.sh` | Also generate from `google/protobuf/descriptor.proto` subset |
| `CMakeLists.txt` | New top-level CMake (currently does not exist) |
