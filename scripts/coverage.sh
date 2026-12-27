#!/usr/bin/env bash
# Aggregate + per-test coverage for the host core. Needs gcovr: run inside `nix develop`
# (or via `nix run .#coverage`). gcov comes from the gcc that Bazel builds with;
# per-test coverage is obtained by resetting .gcda counters between single-test runs.
#
# Usage: scripts/coverage.sh [--filter <catch2-name-substring>]
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"
# BAZEL_STARTUP_OPTS: e.g. --nohome_rc
read -r -a BAZEL <<< "bazel ${BAZEL_STARTUP_OPTS:-}"
REPORTS="$REPO_ROOT/reports/coverage"
FILTER=""
[ "${1:-}" = "--filter" ] && FILTER="${2:-}"

mkdir -p "$REPORTS/per-test"

# 1. Build instrumented binaries.
"${BAZEL[@]}" build --config=coverage //test_host:unit_tests
UNIT_TESTS="$REPO_ROOT/bazel-bin/test_host/unit_tests"
EXEC_ROOT="$("${BAZEL[@]}" info execution_root)"
GCOV="$EXEC_ROOT/$("${BAZEL[@]}" cquery --config=coverage --output=files \
  @cc_archive_gcc_linux_x86_64//:all_files 2>/dev/null | grep -- '-gcov$')"
BUILD="$(cd -P "$REPO_ROOT/bazel-bin" && pwd)/lib/proto_automations"

run_gcovr() {
  gcovr --root "$REPO_ROOT" --filter "$REPO_ROOT/lib/proto_automations/core/" --gcov-executable "$GCOV" \
    --gcov-object-directory "$EXEC_ROOT" "$@" "$BUILD"
}

gcovr_summary() { # args: extra gcovr args; prints "lines: NN.N%"
  run_gcovr --print-summary "$@" 2>/dev/null \
    | sed -n 's/^lines:.*/\0/p'
}

# 2. Aggregate: one full-suite run, then gcovr HTML + console summary.
find "$BUILD" -name '*.gcda' -delete
"$UNIT_TESTS"
echo "── Aggregate coverage ──────────────────────────────────────────────"
run_gcovr --html-details "$REPORTS/index.html" --print-summary
echo "Aggregate report: $REPORTS/index.html"

# 3. Per-test: reset counters, run one test case, capture its own coverage.
mapfile -t TESTS < <("$UNIT_TESTS" --list-tests | sed -n 's/^  \([^ ].*\)$/\1/p')
echo "test,line_pct" > "$REPORTS/per-test-summary.csv"
echo "── Per-test coverage ───────────────────────────────────────────────"
for name in "${TESTS[@]}"; do
  [ -n "$FILTER" ] && [[ "$name" != *"$FILTER"* ]] && continue
  slug="$(printf '%s' "$name" | tr -c 'A-Za-z0-9' '_')"
  find "$BUILD" -name '*.gcda' -delete
  "$UNIT_TESTS" "$name" >/dev/null 2>&1 || true
  line="$(gcovr_summary)"
  pct="$(printf '%s' "$line" | sed -n 's/^lines:[[:space:]]*\([0-9.]*\)%.*/\1/p')"
  run_gcovr --json-summary -o "$REPORTS/per-test/$slug.json" >/dev/null 2>&1 || true
  printf 'Per-test: %-55s %s\n' "$name" "${line:-lines: 0.0%}"
  printf '"%s",%s\n' "$name" "${pct:-0}" >> "$REPORTS/per-test-summary.csv"
done
echo "Per-test summary: $REPORTS/per-test-summary.csv (JSON in $REPORTS/per-test/)"
