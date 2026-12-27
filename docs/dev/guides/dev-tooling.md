# Dev Tooling: Coverage, Profiling, Leak Detection

Bazel builds the code with a compiler it downloads itself; Nix supplies the analysis
tools (lcov, gcovr, valgrind, perf, FlameGraph) so nothing extra is installed on the
host. Bazel (or Bazelisk) must be on the `PATH`.

Enter the shell with `nix develop`, or use the flake apps directly from the repo root.
`leakcheck.sh` and `bench.sh` need no Nix tool and also run on their own.

## Build modes

Configs in `.bazelrc`:

| Config              | Purpose                                      |
|---------------------|----------------------------------------------|
| `--config=coverage` | gcov instrumentation                         |
| `--config=asan`     | ASan+UBSan+LSan                              |
| `--config=profile`  | optimized + symbols and frame pointers       |

`coverage` and `asan` need the Linux x86_64 gcc. They instrument `core/` and `compiler/`
only, so vendored code (nanopb, rapidyaml) stays uninstrumented.

gcov writes its data next to the object files, so `coverage` compiles outside Bazel's
sandbox, and `coverage.sh` reads the data with the gcov of the same gcc.

If your `~/.bazelrc` breaks these builds, set `BAZEL_STARTUP_OPTS=--nohome_rc`: every
script passes it to Bazel.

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

- **Sanitizers** are the fast default. An LSan
  suppression file (`test_host/lsan.supp`) silences one leak inside vendored
  rapidyaml; the `asan` config wires it via `LSAN_OPTIONS`.
- **Valgrind** needs glibc debug symbols. The host glibc is stripped (no
  `libc6-dbg`), so the `--valgrind` path starts the Bazel-built program with the loader
  and glibc of the Nix `valgrind` devShell, where Valgrind can resolve symbols.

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
