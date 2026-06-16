#!/usr/bin/env bash
# CPU profiling via perf + FlameGraph.
#   default     profile pa_bench
#   --tests     profile the unit_tests binary instead
#   [N]         iteration count passed to pa_bench (default 2000000)
# Run inside `nix develop` (or via `nix run .#profile`).
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC="$REPO_ROOT/test_host"
BUILD="$SRC/build-profile"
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

cmake -B "$BUILD" -S "$SRC" -DPA_PROFILE=ON >/dev/null
cmake --build "$BUILD" --target "$TARGET" -j

DATA="$REPORTS/perf.data"
if [ "$TARGET" = "pa_bench" ]; then
  perf record --call-graph dwarf -o "$DATA" -- "$BUILD/pa_bench" "$ITERS"
else
  perf record --call-graph dwarf -o "$DATA" -- "$BUILD/unit_tests"
fi

perf script -i "$DATA" | stackcollapse-perf.pl | flamegraph.pl > "$REPORTS/flame.svg"
perf report -i "$DATA" --stdio 2>/dev/null | head -40 > "$REPORTS/perf-report.txt" || true
echo "Flamegraph:  $REPORTS/flame.svg"
echo "Top symbols: $REPORTS/perf-report.txt"
