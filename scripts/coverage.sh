#!/usr/bin/env bash
# Aggregate + per-test coverage for the host core. Run inside `nix develop`
# (or via `nix run .#coverage`). Uses gcovr (robust with gcc 13's gcov format);
# per-test coverage is obtained by resetting .gcda counters between single-test runs.
#
# Usage: scripts/coverage.sh [--filter <catch2-name-substring>]
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC="$REPO_ROOT/test_host"
BUILD="$SRC/build-coverage"
REPORTS="$REPO_ROOT/reports/coverage"
COV_FILTER="$REPO_ROOT/lib/proto_automations/core/"
FILTER=""
[ "${1:-}" = "--filter" ] && FILTER="${2:-}"

mkdir -p "$REPORTS/per-test"

# 1. Build instrumented binaries.
cmake -B "$BUILD" -S "$SRC" -DPA_COVERAGE=ON >/dev/null
cmake --build "$BUILD" -j

gcovr_summary() { # args: extra gcovr args; prints "lines: NN.N%"
  gcovr --root "$REPO_ROOT" --filter "$COV_FILTER" --print-summary "$@" 2>/dev/null \
    | sed -n 's/^lines:.*/\0/p'
}

# 2. Aggregate: one full-suite run, then gcovr HTML + console summary.
find "$BUILD" -name '*.gcda' -delete
( cd "$BUILD" && ctest --output-on-failure )
echo "── Aggregate coverage ──────────────────────────────────────────────"
gcovr --root "$REPO_ROOT" --filter "$COV_FILTER" \
  --html-details "$REPORTS/index.html" --print-summary
echo "Aggregate report: $REPORTS/index.html"

# 3. Per-test: reset counters, run one test case, capture its own coverage.
mapfile -t TESTS < <("$BUILD/unit_tests" --list-tests | sed -n 's/^  \([^ ].*\)$/\1/p')
echo "test,line_pct" > "$REPORTS/per-test-summary.csv"
echo "── Per-test coverage ───────────────────────────────────────────────"
for name in "${TESTS[@]}"; do
  [ -n "$FILTER" ] && [[ "$name" != *"$FILTER"* ]] && continue
  slug="$(printf '%s' "$name" | tr -c 'A-Za-z0-9' '_')"
  find "$BUILD" -name '*.gcda' -delete
  "$BUILD/unit_tests" "$name" >/dev/null 2>&1 || true
  line="$(gcovr_summary)"
  pct="$(printf '%s' "$line" | sed -n 's/^lines:[[:space:]]*\([0-9.]*\)%.*/\1/p')"
  gcovr --root "$REPO_ROOT" --filter "$COV_FILTER" \
    --json-summary -o "$REPORTS/per-test/$slug.json" >/dev/null 2>&1 || true
  printf 'Per-test: %-55s %s\n' "$name" "${line:-lines: 0.0%}"
  printf '"%s",%s\n' "$name" "${pct:-0}" >> "$REPORTS/per-test-summary.csv"
done
echo "Per-test summary: $REPORTS/per-test-summary.csv (JSON in $REPORTS/per-test/)"
