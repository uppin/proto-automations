# Design: Reproducible CPU Profiling, Test Coverage, and Memory-Leak Tooling

**Date:** 2026-06-16
**Status:** Approved (design) — pending implementation plan
**Area:** Dev tooling / host test harness (`test_host/`, repo root)

## Goal

Give the project three host-side developer tools, all reproducible and host-clean
via Nix:

1. **CPU profiling** — flamegraph + `perf report` for engine hot paths.
2. **Test coverage** — aggregate report for the whole suite **and** a per-individual-test breakdown.
3. **Memory-leak protection** — fast sanitizer path for every run, plus a deeper Valgrind pass.

Normal builds (`cmake -B build -S .` from `test_host/`) are unchanged. All tooling is
opt-in via build options and dedicated build directories.

## Foundation: Nix flake

A pinned `flake.nix` + `flake.lock` at the repo root provides a `devShell` so the
entire toolchain is reproducible and does not touch the host system.

devShell packages:

- **Build:** `gcc13`, `cmake`, `ninja`
- **Coverage:** `lcov`, `gcovr`
- **Leaks:** `valgrind` (sanitizers are built into gcc — no package needed)
- **CPU:** `linuxPackages.perf` (with `/usr/bin/perf` as runtime fallback), `flamegraph`
  (provides `stackcollapse-perf.pl` + `flamegraph.pl`)
- **Misc:** `python3`, `protobuf` / `nanopb` so `scripts/gen_nanopb.sh` and
  `example/spec/build_example_spec.py` continue to work in-shell

`nix develop` enters the shell. Flakes are already enabled on the host
(`extra-experimental-features = nix-command flakes`, Nix 2.34).

## Build modes (CMake)

Add three mutually-exclusive, default-OFF options to `test_host/CMakeLists.txt`.
Each is meant to be used in its own build directory so artifacts never mix:

| Option              | Flags                                                              | Build dir          |
|---------------------|-------------------------------------------------------------------|--------------------|
| `-DPA_COVERAGE=ON`  | `--coverage -O0 -g`                                               | `build-coverage/`  |
| `-DPA_SANITIZE=ON`  | `-fsanitize=address,undefined,leak -fno-omit-frame-pointer -g`   | `build-asan/`      |
| `-DPA_PROFILE=ON`   | `-O2 -g -fno-omit-frame-pointer`                                  | `build-profile/`   |

Flags are applied to the project's own targets (core, compiler, tests, bench),
not to vendored third-party targets (nanopb, rapidyaml) where practical, to keep
sanitizer/coverage noise down. Existing style and target structure are preserved
(no reformatting).

### Benchmark harness

A new `pa_bench` executable built from a `test_host/benchmarks/` directory. It runs
deterministic loops over engine hot paths:

- wire decode (`Decoder`)
- expression evaluation (`ExprEvaluator`)
- `run_triggers`
- behavior-tree `tick`

It links `proto_automations_core`, reuses existing fixtures/specs, and is the primary
target for CPU profiling. It is also useful standalone for rough timing.

## Entry points: flake apps + scripts

Thin scripts live in `scripts/`; each is also wired as a flake app so it can be run
from anywhere with a single command.

| Flake app            | Script                 | What it does                                                                                   |
|----------------------|------------------------|------------------------------------------------------------------------------------------------|
| `nix run .#coverage` | `scripts/coverage.sh`  | Configure `build-coverage/`, build, `ctest`; emit aggregate gcovr HTML + console summary; then per-test pass (§ Per-test coverage). |
| `nix run .#leakcheck`| `scripts/leakcheck.sh` | Default: build `build-asan/`, run `ctest` (sanitizers active). `--valgrind`: memcheck on `unit_tests` with `--leak-check=full --error-exitcode=1`. |
| `nix run .#profile`  | `scripts/profile.sh`   | Build `build-profile/`, `perf record` `pa_bench` (or `--tests` for the suite), produce flamegraph SVG + `perf report` text. |
| `nix run .#bench`     | (builds/runs `pa_bench`) | Build and run the benchmark harness directly (timing, no perf).                              |

Scripts assume they run inside `nix develop`; the flake apps wrap them with the
correct toolchain on `PATH`. Outputs go to a git-ignored `reports/` directory
(coverage HTML, flamegraph SVG, perf data, per-test info).

## Per-test coverage

Mechanism, driven by `scripts/coverage.sh`:

1. Enumerate Catch2 test cases: `unit_tests --list-tests` (parsed to test-case names).
2. For each (optionally name-filtered) test case:
   - `lcov --zerocounters --directory build-coverage`
   - run `unit_tests "<test name>"`
   - `lcov --capture --directory build-coverage --output-file reports/per-test/<slug>.info`
3. Produce a summary table: test name → lines covered / branches covered, plus the
   per-test `.info` files for drill-down.

A `--filter <pattern>` argument scopes the per-test pass (running every case is slower).
The aggregate report comes from a single full-suite run, separate from the per-test loop.

## Verification

The tooling is smoke-tested with real output, not assumptions:

- **coverage:** aggregate report is generated and non-empty; per-test pass produces at
  least one `.info` + a summary line.
- **leaks:** sanitizer `ctest` run is clean; `--valgrind` pass exits 0 ("no leaks are possible").
- **profile:** `pa_bench` runs; `perf record` + flamegraph produce a non-empty SVG and a
  `perf report` with engine symbols resolved.

## Non-goals

- CI wiring / GitHub Actions (separate effort).
- Profiling/coverage of the Arduino/ESP32 facade (host core only).
- Coverage gating thresholds (report only, for now).
- direnv integration (can be added later; not required).

## Files touched / added

- `flake.nix`, `flake.lock` (new, repo root)
- `test_host/CMakeLists.txt` (build options, `pa_bench` target)
- `test_host/benchmarks/` (new harness sources)
- `scripts/coverage.sh`, `scripts/leakcheck.sh`, `scripts/profile.sh` (new)
- `.gitignore` (ignore `reports/`, `build-*/`, `result` nix symlink)
