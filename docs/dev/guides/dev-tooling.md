# Dev Tooling: Coverage, Profiling, Leak Detection

Reproducible, host-clean developer tooling via a Nix flake. The **host compiler
(gcc 13.3)** builds the code; Nix supplies the analysis tools (lcov, gcovr,
valgrind, perf, FlameGraph) so nothing extra is installed on the host.

Enter the shell with `nix develop`, or use the flake apps directly from the repo root.

## Why host compiler + Nix tools

The host already builds the suite cleanly. Pinning a Nix compiler instead caused a
glibc/libstdc++ ABI mismatch (Nix glibc loaded under the system loader SIGFPEs at
startup), and would also desync `gcov` from the compiler that produced the `.gcda`
files. So the default shell uses `mkShellNoCC` (no Nix compiler) and the host gcc.
The one exception is the Valgrind deep pass — see below.

## Build modes

Opt-in CMake options (default OFF), each used in its own build dir:

| Option            | Purpose              | Build dir                   |
|-------------------|----------------------|-----------------------------|
| `-DPA_COVERAGE=ON`| gcov instrumentation | `test_host/build-coverage`  |
| `-DPA_SANITIZE=ON`| ASan+UBSan+LSan      | `test_host/build-asan`      |
| `-DPA_PROFILE=ON` | optimized + symbols  | `test_host/build-profile`   |

Normal `cmake -B build -S .` builds are unchanged. Flags ride an INTERFACE target
(`pa_build_mode`) linked into the project libraries, so vendored code (nanopb,
rapidyaml) stays uninstrumented.

## Commands

| Command | What it does |
|---------|--------------|
| `nix run .#coverage [-- --filter <pattern>]` | Aggregate gcovr HTML (`reports/coverage/index.html`) + per-test summary (`reports/coverage/per-test-summary.csv`). Per-test coverage resets `.gcda` between single-test runs. |
| `nix run .#leakcheck` | Sanitizer build + suite (ASan+UBSan+LSan). Fast default. |
| `nix run .#leakcheck -- --valgrind` | Valgrind memcheck (deep, slow). Re-execs into the Nix `valgrind` devShell. |
| `nix run .#profile [-- <iters>] [-- --tests]` | perf-record `pa_bench` (or the suite) → flamegraph (`reports/profile/flame.svg`). |
| `nix run .#bench [-- <iters>]` | Build + run the `pa_bench` hot-path harness for timing (no perf). |

Reports land in the git-ignored `reports/` directory.

## Leak detection notes

- **Sanitizers** are the fast default and run with the host compiler. An LSan
  suppression file (`test_host/lsan.supp`) silences one leak inside vendored
  rapidyaml; `leakcheck.sh` wires it via `LSAN_OPTIONS`.
- **Valgrind** needs glibc debug symbols. The host glibc is stripped (no
  `libc6-dbg`), so the `--valgrind` path builds the target with a **consistent Nix
  toolchain** (Nix gcc + Nix glibc + `glibc.debug`) in the `valgrind` devShell, where
  Valgrind can resolve symbols. This is the only path that uses the Nix compiler.

## Profiling notes

- `perf` needs `kernel.perf_event_paranoid <= 2`; the profile script detects a higher
  value and prints the fix:

  ```
  sudo sysctl kernel.perf_event_paranoid=1
  ```

  (Make it permanent in `/etc/sysctl.conf` if desired.) Without it, `perf record`
  cannot sample. Use `nix run .#bench` for timing when perf is unavailable.
- The `pa_bench` harness lives in `test_host/benchmarks/` and drives decode →
  evaluate → run_triggers → tick. Extend it as new hot paths appear.
