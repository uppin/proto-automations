#!/usr/bin/env bash
# Memory-leak / memory-error detection.
#   default       sanitizer build (ASan+UBSan+LSan) + run the suite
#   --valgrind    Valgrind memcheck on unit_tests (slower, deeper)
# Run inside `nix develop` (or via `nix run .#leakcheck`).
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC="$REPO_ROOT/test_host"

if [ "${1:-}" = "--valgrind" ]; then
  BUILD="$SRC/build-profile"
  cmake -B "$BUILD" -S "$SRC" -DPA_PROFILE=ON >/dev/null
  cmake --build "$BUILD" --target unit_tests -j
  valgrind --leak-check=full --show-leak-kinds=all --errors-for-leak-kinds=definite \
    --error-exitcode=1 "$BUILD/unit_tests"
  echo "Valgrind: no definite leaks/errors (exit 0)."
else
  BUILD="$SRC/build-asan"
  cmake -B "$BUILD" -S "$SRC" -DPA_SANITIZE=ON >/dev/null
  cmake --build "$BUILD" -j
  ASAN_OPTIONS="detect_leaks=1:halt_on_error=1" \
  UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1" \
    "$BUILD/unit_tests"
  echo "Sanitizers: clean (ASan+UBSan+LSan)."
fi
