# TODO

## YAML Compiler — CLI & WASM (follow-up to PR #8)

Core library shipped in `steep-quark` (#8). Remaining tooling:

- [ ] `tools/proto_automations_compile.cpp` — CLI: `--descriptor-set <path> [--in <yaml>] [--out <pb>]`
- [ ] `tools/proto_automations_decompile.cpp` — CLI: `--descriptor-set <path> [--in <pb>] [--out <yaml>]`
- [ ] `wasm/CMakeLists.txt` — emscripten build for browser/Node targets
- [ ] `wasm/bindings.cpp` — C ABI shims (`pa_compile`, `pa_decompile`)
- [ ] `wasm/test/roundtrip.mjs` — Node.js sanity test against the 3 acceptance fixtures
- [ ] `scripts/gen_nanopb.sh` — document descriptor set generation step
- [ ] `CLAUDE.md` — update if compiler API needs documenting
- [ ] `README.md` — update YAML Compiler section once WASM is shipped (remove "deferred" note)

**PRD**: `docs/ft/tooling/yaml-spec-compiler.md`
