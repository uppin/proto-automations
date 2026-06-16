# Dev Tooling: Coverage / CPU Profiling / Leak Detection — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add reproducible, host-clean developer tooling — CPU profiling (flamegraph), test coverage (aggregate + per-test), and memory-leak detection (sanitizers + Valgrind) — driven by a Nix flake devShell.

**Architecture:** A pinned `flake.nix` devShell supplies the whole toolchain. `test_host/CMakeLists.txt` gains three opt-in, default-OFF build modes (`PA_COVERAGE`, `PA_SANITIZE`, `PA_PROFILE`) carried by an INTERFACE target so vendored code stays untouched. A new `pa_bench` harness exercises engine hot paths for the profiler. Thin `scripts/*.sh` do the real work and are also exposed as flake apps (`nix run .#coverage|.#leakcheck|.#profile|.#bench`).

**Tech Stack:** Nix flakes, CMake 3.16+, GCC 13, Catch2 v3, gcov/lcov/gcovr, GCC sanitizers, Valgrind, perf, FlameGraph.

**Conventions:** This is infrastructure (Nix/CMake/shell), so steps are "build artifact → run it → verify real output → commit" rather than red-green TDD. Verify with actual command output, never assumptions. End every commit message with the `Co-Authored-By` trailer from CLAUDE.md. All `cmake`/`ctest` invocations run from `test_host/` per CLAUDE.md; scripts handle the `cd` themselves.

---

## File Structure

- `flake.nix` (new, repo root) — devShell + flake apps. Single source of toolchain truth.
- `flake.lock` (new, repo root, generated) — pins nixpkgs.
- `.gitignore` (modify) — ignore `build-*/`, `reports/`, `result`.
- `test_host/CMakeLists.txt` (modify) — `pa_build_mode` INTERFACE target + options; `pa_bench` exe.
- `test_host/benchmarks/bench_main.cpp` (new) — hot-path benchmark harness.
- `scripts/coverage.sh` (new) — aggregate + per-test coverage.
- `scripts/leakcheck.sh` (new) — sanitizer run + `--valgrind` memcheck.
- `scripts/profile.sh` (new) — perf record + flamegraph for `pa_bench`/`--tests`.

---

## Task 1: Nix flake devShell + ignores

**Files:**
- Create: `flake.nix`
- Modify: `.gitignore`

- [ ] **Step 1: Write `flake.nix` with a devShell (apps added in Task 7)**

```nix
{
  description = "proto-automations dev tooling: coverage, profiling, leak detection";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-24.05";

  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = import nixpkgs { inherit system; };
      toolchain = [
        pkgs.gcc13
        pkgs.cmake
        pkgs.ninja
        pkgs.lcov
        pkgs.gcovr
        pkgs.valgrind
        pkgs.linuxPackages.perf
        pkgs.flamegraph
        pkgs.python3
        pkgs.protobuf
        pkgs.nanopb
      ];
    in {
      devShells.${system}.default = pkgs.mkShell {
        packages = toolchain;
        shellHook = ''
          echo "proto-automations devShell: gcc=$(gcc -dumpversion) cmake=$(cmake --version | head -1)"
          echo "tools: lcov gcovr valgrind perf flamegraph"
        '';
      };
    };
}
```

- [ ] **Step 2: Append tooling artifacts to `.gitignore`**

Add these lines to the end of `.gitignore` (create the file if it does not exist):

```gitignore
# Dev tooling build dirs and reports
build-coverage/
build-asan/
build-profile/
reports/
# Nix build symlink
result
```

- [ ] **Step 3: Verify the devShell builds and exposes the toolchain**

Run from repo root:
```bash
nix develop --command bash -c 'gcc -dumpversion && which lcov gcovr valgrind perf flamegraph.pl gcovr'
```
Expected: GCC `13`, and resolved paths for `lcov`, `gcovr`, `valgrind`, `perf`, `flamegraph.pl`. This also generates `flake.lock`.

- [ ] **Step 4: Commit**

```bash
git add flake.nix flake.lock .gitignore
git commit -m "feat(tooling): add Nix flake devShell for coverage/profiling/leak tools

Co-Authored-By: Claude Opus 4.8 (1M context) <noreply@anthropic.com>"
```

---

## Task 2: CMake build-mode options

**Files:**
- Modify: `test_host/CMakeLists.txt`

- [ ] **Step 1: Add the `pa_build_mode` INTERFACE target and options**

Insert immediately after the `set(CMAKE_CXX_STANDARD_REQUIRED ON)` line (around line 5), before the `nanopb` library:

```cmake
# ── Opt-in build modes (default OFF; use a dedicated build dir for each) ───────
option(PA_COVERAGE "Build with gcov coverage instrumentation" OFF)
option(PA_SANITIZE "Build with Address/UB/Leak sanitizers"     OFF)
option(PA_PROFILE  "Build optimized with frame pointers for perf" OFF)

add_library(pa_build_mode INTERFACE)
if(PA_COVERAGE)
  target_compile_options(pa_build_mode INTERFACE --coverage -O0 -g)
  target_link_options(pa_build_mode INTERFACE --coverage)
endif()
if(PA_SANITIZE)
  target_compile_options(pa_build_mode INTERFACE
    -fsanitize=address,undefined,leak -fno-omit-frame-pointer -g)
  target_link_options(pa_build_mode INTERFACE -fsanitize=address,undefined,leak)
endif()
if(PA_PROFILE)
  target_compile_options(pa_build_mode INTERFACE -O2 -g -fno-omit-frame-pointer)
endif()
```

- [ ] **Step 2: Link `pa_build_mode` into project (non-vendored) targets**

Add `pa_build_mode` to the `target_link_libraries` of each project library so its
flags propagate to that library's sources and onward to the executables. Make these
edits (do **not** touch `nanopb` or `rapidyaml`):

- `proto_automations_core` (line ~32): `target_link_libraries(proto_automations_core PUBLIC nanopb pa_build_mode)`
- `proto_automations_compiler` (line ~62): append `pa_build_mode` to its `PUBLIC` libs.
- `pa_compiler_core` (line ~83): append `pa_build_mode` to its `PUBLIC` libs.

(The executables `unit_tests` and `pa_bench` inherit via these PUBLIC links; `pa_compiler_abi` inherits via `pa_compiler_core`.)

- [ ] **Step 3: Verify a normal build is unaffected**

Run from `test_host/`:
```bash
cmake -B build -S . >/dev/null && cmake --build build -j 2>&1 | tail -3
ctest --test-dir build --output-on-failure 2>&1 | tail -3
```
Expected: builds clean, all tests pass — no flags changed for the default build.

- [ ] **Step 4: Verify a coverage build configures and produces `.gcno` files**

Run from `test_host/`:
```bash
cmake -B build-coverage -S . -DPA_COVERAGE=ON >/dev/null && cmake --build build-coverage -j 2>&1 | tail -2
find build-coverage -name '*.gcno' | head -3
```
Expected: build succeeds; at least one `.gcno` file listed (instrumentation present).

- [ ] **Step 5: Commit**

```bash
git add test_host/CMakeLists.txt
git commit -m "feat(tooling): add PA_COVERAGE/PA_SANITIZE/PA_PROFILE build modes

Co-Authored-By: Claude Opus 4.8 (1M context) <noreply@anthropic.com>"
```

---

## Task 3: Benchmark harness (`pa_bench`)

**Files:**
- Create: `test_host/benchmarks/bench_main.cpp`
- Modify: `test_host/CMakeLists.txt`

- [ ] **Step 1: Write the benchmark harness**

Reuses `test_helpers.hpp` (header-only, no Catch2 dependency) to build a spec and drive
the engine. Exercises decode → evaluate → run_triggers via repeated `on_message`, plus
`tick()` cadence.

Create `test_host/benchmarks/bench_main.cpp`:

```cpp
// Microbenchmark harness for engine hot paths. Built with -DPA_PROFILE=ON and
// profiled under perf; also runnable standalone for rough timing.
#include "proto_automations/engine.hpp"
#include "test_helpers.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace proto_automations;
using namespace proto_automations::test;

namespace {

// Bool-edge spec: msg_id 1, field tag 1, fires a handler on rising edge.
std::vector<std::uint8_t> make_spec() {
    SpecGuard sg;
    auto& s = sg.spec;
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = 1;

    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 1);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = 1;

    s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
    s.triggers[0].condition_root = 0;
    s.triggers[0].fire_mode = proto_automations_FireMode_FIRE_MODE_EDGE;
    s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
    s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
    s.triggers[0].actions[0].kind.call_handler.name = strdup("on_edge");

    std::vector<std::uint8_t> blob;
    encode_spec(s, blob);
    return blob;
}

std::vector<std::uint8_t> make_payload(bool value) {
    std::vector<std::uint8_t> p;
    append_tag(p, 1, 0);
    append_varint(p, value ? 1 : 0);
    return p;
}

} // namespace

int main(int argc, char** argv) {
    const long iters = (argc > 1) ? std::strtol(argv[1], nullptr, 10) : 2'000'000L;

    FakeClock clock;
    FakeHandlers handlers;
    Engine engine;
    engine.set_clock(&clock);
    engine.set_handlers(&handlers);

    auto spec = make_spec();
    std::string err;
    if (engine.load_spec("bench", spec.data(), spec.size(), err) != Engine::LoadResult::kOk) {
        std::fprintf(stderr, "load_spec failed: %s\n", err.c_str());
        return 1;
    }

    auto hi = make_payload(true);
    auto lo = make_payload(false);

    auto start = std::chrono::steady_clock::now();
    for (long i = 0; i < iters; ++i) {
        clock.t = static_cast<std::uint64_t>(i);
        const auto& p = (i & 1) ? hi : lo; // alternate to drive edges
        engine.on_message(1, p.data(), p.size());
        if ((i & 0x3FF) == 0)
            engine.tick();
    }
    auto end = std::chrono::steady_clock::now();

    double ms = std::chrono::duration<double, std::milli>(end - start).count();
    std::printf("pa_bench: %ld iters in %.2f ms (%.0f msg/s), handler calls=%d\n",
                iters, ms, iters / (ms / 1000.0), handlers.calls["on_edge"]);
    return 0;
}
```

- [ ] **Step 2: Add the `pa_bench` target to `test_host/CMakeLists.txt`**

Append after the `unit_tests` target block (after line ~123):

```cmake
# ── Benchmark harness (profiled under perf via scripts/profile.sh) ────────────
add_executable(pa_bench benchmarks/bench_main.cpp)
target_include_directories(pa_bench PRIVATE tests)
target_link_libraries(pa_bench PRIVATE proto_automations_core)
```

(`pa_bench` includes `tests/` for `test_helpers.hpp`; it inherits build-mode flags
through `proto_automations_core`'s PUBLIC link to `pa_build_mode`.)

- [ ] **Step 3: Build and run the harness**

Run from `test_host/`:
```bash
cmake -B build-profile -S . -DPA_PROFILE=ON >/dev/null && cmake --build build-profile --target pa_bench -j 2>&1 | tail -2
./build-profile/pa_bench 200000
```
Expected: prints a line like `pa_bench: 200000 iters in <N> ms (<N> msg/s), handler calls=<N>` with a non-zero msg/s.

- [ ] **Step 4: Commit**

```bash
git add test_host/benchmarks/bench_main.cpp test_host/CMakeLists.txt
git commit -m "feat(tooling): add pa_bench engine hot-path harness

Co-Authored-By: Claude Opus 4.8 (1M context) <noreply@anthropic.com>"
```

---

## Task 4: `scripts/coverage.sh` (aggregate + per-test)

**Files:**
- Create: `scripts/coverage.sh`

- [ ] **Step 1: Write the coverage script**

Create `scripts/coverage.sh` (then `chmod +x`):

```bash
#!/usr/bin/env bash
# Aggregate + per-test coverage. Run inside `nix develop` (or via `nix run .#coverage`).
# Usage: scripts/coverage.sh [--filter <catch2-name-pattern>]
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$REPO_ROOT/test_host/build-coverage"
REPORTS="$REPO_ROOT/reports/coverage"
FILTER=""
[ "${1:-}" = "--filter" ] && FILTER="${2:-}"

mkdir -p "$REPORTS/per-test"

# 1. Build instrumented binaries.
cmake -B "$BUILD" -S "$REPO_ROOT/test_host" -DPA_COVERAGE=ON >/dev/null
cmake --build "$BUILD" -j

# 2. Aggregate: one full-suite run, then gcovr HTML + console summary.
( cd "$BUILD" && ctest --output-on-failure )
gcovr --root "$REPO_ROOT" \
  --filter "$REPO_ROOT/lib/proto_automations/core/" \
  --html-details "$REPORTS/index.html" \
  --print-summary
echo "Aggregate coverage report: $REPORTS/index.html"

# 3. Per-test: reset counters, run one test case, capture its own info file.
mapfile -t TESTS < <("$BUILD/unit_tests" --list-tests \
  | sed -n 's/^  \([^ ].*\)$/\1/p')
echo "test,line_pct,lines_covered,lines_total" > "$REPORTS/per-test-summary.csv"
for name in "${TESTS[@]}"; do
  [ -n "$FILTER" ] && [[ "$name" != *"$FILTER"* ]] && continue
  slug="$(echo "$name" | tr -c 'A-Za-z0-9' '_' )"
  lcov --quiet --zerocounters --directory "$BUILD"
  "$BUILD/unit_tests" "$name" >/dev/null 2>&1 || true
  info="$REPORTS/per-test/$slug.info"
  lcov --quiet --capture --directory "$BUILD" --output-file "$info" \
    --rc geninfo_unexecuted_blocks=1 2>/dev/null || true
  pct="$(lcov --summary "$info" 2>/dev/null | sed -n 's/.*lines\.*: \([0-9.]*\)%.*/\1/p')"
  echo "Per-test: $name -> ${pct:-0}% lines"
  echo "\"$name\",${pct:-0},,," >> "$REPORTS/per-test-summary.csv"
done
echo "Per-test summary: $REPORTS/per-test-summary.csv (info files in $REPORTS/per-test/)"
```

Note on enumeration: Catch2 v3 `--list-tests` prints each test name indented two
spaces (tag lines are indented four), so `sed -n 's/^  \([^ ].*\)$/\1/p'` extracts names.

- [ ] **Step 2: Make it executable**

```bash
chmod +x scripts/coverage.sh
```

- [ ] **Step 3: Run it and verify reports are produced**

Run from repo root inside the devShell:
```bash
nix develop --command bash -c 'scripts/coverage.sh --filter "engine"'
```
Expected: prints a gcovr summary (lines/branches %), writes `reports/coverage/index.html` (non-empty), and `reports/coverage/per-test-summary.csv` with at least one row, plus one `.info` file under `reports/coverage/per-test/`.

- [ ] **Step 4: Verify outputs exist and are non-empty**

```bash
test -s reports/coverage/index.html && echo "HTML ok"
test -s reports/coverage/per-test-summary.csv && echo "CSV ok"
ls reports/coverage/per-test/*.info >/dev/null && echo "per-test info ok"
```
Expected: `HTML ok`, `CSV ok`, `per-test info ok`.

- [ ] **Step 5: Commit**

```bash
git add scripts/coverage.sh
git commit -m "feat(tooling): add coverage.sh (aggregate + per-test gcov/lcov)

Co-Authored-By: Claude Opus 4.8 (1M context) <noreply@anthropic.com>"
```

---

## Task 5: `scripts/leakcheck.sh` (sanitizers + Valgrind)

**Files:**
- Create: `scripts/leakcheck.sh`

- [ ] **Step 1: Write the leakcheck script**

Create `scripts/leakcheck.sh` (then `chmod +x`):

```bash
#!/usr/bin/env bash
# Memory-leak / memory-error detection.
#   default       sanitizer build (ASan+UBSan+LSan) + ctest
#   --valgrind    Valgrind memcheck on unit_tests (slower, deeper)
# Run inside `nix develop` (or via `nix run .#leakcheck`).
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

if [ "${1:-}" = "--valgrind" ]; then
  BUILD="$REPO_ROOT/test_host/build-profile"
  cmake -B "$BUILD" -S "$REPO_ROOT/test_host" -DPA_PROFILE=ON >/dev/null
  cmake --build "$BUILD" --target unit_tests -j
  valgrind --leak-check=full --show-leak-kinds=all --error-exitcode=1 \
    "$BUILD/unit_tests"
  echo "Valgrind: no leaks/errors (exit 0)."
else
  BUILD="$REPO_ROOT/test_host/build-asan"
  cmake -B "$BUILD" -S "$REPO_ROOT/test_host" -DPA_SANITIZE=ON >/dev/null
  cmake --build "$BUILD" -j
  ASAN_OPTIONS="detect_leaks=1:halt_on_error=1" \
  UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1" \
    "$BUILD/unit_tests"
  echo "Sanitizers: clean (ASan+UBSan+LSan)."
fi
```

- [ ] **Step 2: Make it executable**

```bash
chmod +x scripts/leakcheck.sh
```

- [ ] **Step 3: Run the sanitizer path and verify it is clean**

Run from repo root inside the devShell:
```bash
nix develop --command bash -c 'scripts/leakcheck.sh'
```
Expected: tests run to completion with no ASan/LSan/UBSan diagnostics; ends with `Sanitizers: clean (ASan+UBSan+LSan).` If a real leak/UB is found, the run exits non-zero with a sanitizer report — that is a genuine finding to fix, not a tooling bug.

- [ ] **Step 4: Run the Valgrind path and verify it exits 0**

```bash
nix develop --command bash -c 'scripts/leakcheck.sh --valgrind' 2>&1 | tail -5
```
Expected: ends with `Valgrind: no leaks/errors (exit 0).` (Valgrind is slow — this may take a few minutes.)

- [ ] **Step 5: Commit**

```bash
git add scripts/leakcheck.sh
git commit -m "feat(tooling): add leakcheck.sh (sanitizers + Valgrind)

Co-Authored-By: Claude Opus 4.8 (1M context) <noreply@anthropic.com>"
```

---

## Task 6: `scripts/profile.sh` (perf + flamegraph)

**Files:**
- Create: `scripts/profile.sh`

- [ ] **Step 1: Write the profile script**

Create `scripts/profile.sh` (then `chmod +x`):

```bash
#!/usr/bin/env bash
# CPU profiling via perf + FlameGraph.
#   default     profile pa_bench
#   --tests     profile the unit_tests binary instead
#   [N]         iteration count passed to pa_bench (default 2000000)
# Run inside `nix develop` (or via `nix run .#profile`).
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$REPO_ROOT/test_host/build-profile"
REPORTS="$REPO_ROOT/reports/profile"
mkdir -p "$REPORTS"

TARGET="pa_bench"
ITERS="2000000"
for arg in "$@"; do
  case "$arg" in
    --tests) TARGET="unit_tests" ;;
    *[0-9]*) ITERS="$arg" ;;
  esac
done

# perf needs perf_event_paranoid <= 2 to sample without root.
paranoid="$(cat /proc/sys/kernel/perf_event_paranoid 2>/dev/null || echo 3)"
if [ "$paranoid" -gt 2 ]; then
  echo "WARNING: kernel.perf_event_paranoid=$paranoid blocks user-space sampling." >&2
  echo "  Run once: sudo sysctl kernel.perf_event_paranoid=1" >&2
fi

cmake -B "$BUILD" -S "$REPO_ROOT/test_host" -DPA_PROFILE=ON >/dev/null
cmake --build "$BUILD" --target "$TARGET" -j

DATA="$REPORTS/perf.data"
if [ "$TARGET" = "pa_bench" ]; then
  perf record --call-graph dwarf -o "$DATA" -- "$BUILD/pa_bench" "$ITERS"
else
  perf record --call-graph dwarf -o "$DATA" -- "$BUILD/unit_tests"
fi

perf script -i "$DATA" | stackcollapse-perf.pl | flamegraph.pl > "$REPORTS/flame.svg"
perf report -i "$DATA" --stdio 2>/dev/null | head -30 > "$REPORTS/perf-report.txt" || true
echo "Flamegraph: $REPORTS/flame.svg"
echo "Top symbols: $REPORTS/perf-report.txt"
```

- [ ] **Step 2: Make it executable**

```bash
chmod +x scripts/profile.sh
```

- [ ] **Step 3: Run it and verify a flamegraph is produced**

Run from repo root inside the devShell:
```bash
nix develop --command bash -c 'scripts/profile.sh 500000' 2>&1 | tail -5
```
Expected: prints `Flamegraph: .../flame.svg` and `Top symbols: ...`. If the paranoid warning appears and `perf record` fails, run the suggested `sudo sysctl` and retry.

- [ ] **Step 4: Verify outputs are non-empty and contain engine symbols**

```bash
test -s reports/profile/flame.svg && echo "SVG ok"
grep -qiE 'Engine|Evaluator|Decoder|run_triggers' reports/profile/perf-report.txt && echo "symbols ok"
```
Expected: `SVG ok` and `symbols ok` (engine symbols resolved thanks to `-g -fno-omit-frame-pointer`).

- [ ] **Step 5: Commit**

```bash
git add scripts/profile.sh
git commit -m "feat(tooling): add profile.sh (perf + flamegraph for pa_bench)

Co-Authored-By: Claude Opus 4.8 (1M context) <noreply@anthropic.com>"
```

---

## Task 7: Wire scripts as flake apps

**Files:**
- Modify: `flake.nix`

- [ ] **Step 1: Add an `apps` output that wraps each script with the toolchain on PATH**

In `flake.nix`, replace the `outputs` `in { ... }` body so it also defines `apps`.
Use `writeShellApplication` so the scripts run with all tools resolved regardless of
the caller's environment. The full updated `outputs` block:

```nix
  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = import nixpkgs { inherit system; };
      toolchain = [
        pkgs.gcc13
        pkgs.cmake
        pkgs.ninja
        pkgs.lcov
        pkgs.gcovr
        pkgs.valgrind
        pkgs.linuxPackages.perf
        pkgs.flamegraph
        pkgs.python3
        pkgs.protobuf
        pkgs.nanopb
      ];
      mkApp = name: script: let
        wrapper = pkgs.writeShellApplication {
          name = "pa-${name}";
          runtimeInputs = toolchain;
          text = ''exec "$PWD/scripts/${script}" "$@"'';
        };
      in { type = "app"; program = "${wrapper}/bin/pa-${name}"; };
    in {
      devShells.${system}.default = pkgs.mkShell {
        packages = toolchain;
        shellHook = ''
          echo "proto-automations devShell: gcc=$(gcc -dumpversion) cmake=$(cmake --version | head -1)"
          echo "tools: lcov gcovr valgrind perf flamegraph"
        '';
      };
      apps.${system} = {
        coverage  = mkApp "coverage"  "coverage.sh";
        leakcheck = mkApp "leakcheck" "leakcheck.sh";
        profile   = mkApp "profile"   "profile.sh";
        bench     = mkApp "bench"     "profile.sh"; # bench == profile of pa_bench
      };
    };
```

Note: the `bench` app reuses `profile.sh` (which builds and runs `pa_bench`). If a
no-perf timing-only run is wanted later, add a dedicated `bench.sh`; not needed now (YAGNI).

- [ ] **Step 2: Verify the apps resolve and run**

Run from repo root (these must be run from the repo root because the wrapper uses `$PWD/scripts`):
```bash
nix run .#leakcheck 2>&1 | tail -3
```
Expected: same clean sanitizer output as Task 5, ending `Sanitizers: clean (ASan+UBSan+LSan).`

- [ ] **Step 3: Verify the coverage app**

```bash
nix run .#coverage -- --filter engine 2>&1 | tail -3
```
Expected: gcovr summary printed and `reports/coverage/index.html` refreshed.

- [ ] **Step 4: Commit**

```bash
git add flake.nix flake.lock
git commit -m "feat(tooling): expose coverage/leakcheck/profile/bench as flake apps

Co-Authored-By: Claude Opus 4.8 (1M context) <noreply@anthropic.com>"
```

---

## Task 8: Document the tooling

**Files:**
- Create: `docs/dev/guides/dev-tooling.md`

- [ ] **Step 1: Write a short usage guide**

Create `docs/dev/guides/dev-tooling.md`:

```markdown
# Dev Tooling: Coverage, Profiling, Leak Detection

All tooling is reproducible via the Nix flake — no host packages required.
Enter the shell with `nix develop`, or use the flake apps directly from the repo root.

## Toolchain (Nix devShell)

`nix develop` provides gcc13, cmake, ninja, lcov, gcovr, valgrind, perf, FlameGraph,
python3, protobuf, nanopb.

## Build modes

Opt-in CMake options (default OFF), each used in its own build dir:

| Option            | Purpose            | Build dir          |
|-------------------|--------------------|--------------------|
| `-DPA_COVERAGE=ON`| gcov instrumentation | `test_host/build-coverage` |
| `-DPA_SANITIZE=ON`| ASan+UBSan+LSan      | `test_host/build-asan`     |
| `-DPA_PROFILE=ON` | optimized + symbols  | `test_host/build-profile`  |

Normal `cmake -B build -S .` builds are unchanged.

## Commands

| Command | What it does |
|---------|--------------|
| `nix run .#coverage [-- --filter <pattern>]` | Aggregate gcovr HTML (`reports/coverage/index.html`) + per-test summary (`reports/coverage/per-test-summary.csv`). |
| `nix run .#leakcheck` | Sanitizer build + tests (fast). |
| `nix run .#leakcheck -- --valgrind` | Valgrind memcheck on the suite (deep, slow). |
| `nix run .#profile [-- <iters>] [-- --tests]` | perf-record `pa_bench` (or the test suite) → flamegraph (`reports/profile/flame.svg`). |
| `nix run .#bench` | Build + profile the `pa_bench` hot-path harness. |

Reports land in the git-ignored `reports/` directory.

## Notes

- `perf` needs `kernel.perf_event_paranoid <= 2`; the profile script warns and prints
  the `sudo sysctl kernel.perf_event_paranoid=1` fix if sampling is blocked.
- The `pa_bench` harness lives in `test_host/benchmarks/` and drives decode → evaluate
  → run_triggers → tick. Extend it as new hot paths appear.
```

- [ ] **Step 2: Verify the guide renders and links are accurate**

```bash
test -s docs/dev/guides/dev-tooling.md && echo "guide ok"
```
Expected: `guide ok`. Eyeball the tables for correct paths/commands.

- [ ] **Step 3: Commit**

```bash
git add docs/dev/guides/dev-tooling.md
git commit -m "docs(tooling): usage guide for coverage/profiling/leak tools

Co-Authored-By: Claude Opus 4.8 (1M context) <noreply@anthropic.com>"
```

---

## Final verification (run all entry points end-to-end)

After all tasks, from repo root:

```bash
nix develop --command bash -c '
  cd test_host && cmake -B build -S . >/dev/null && cmake --build build -j >/dev/null &&
  ctest --test-dir build --output-on-failure | tail -2'   # default build still green
nix run .#leakcheck                                        # sanitizers clean
nix run .#coverage -- --filter engine                      # aggregate + per-test report
nix run .#profile -- 500000                                # flamegraph produced
```

Expected: default suite passes, sanitizers clean, coverage report + per-test CSV exist,
flamegraph SVG exists with engine symbols. Report any failure with the actual output —
do not claim success without it.
