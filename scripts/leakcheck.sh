#!/usr/bin/env bash
# Memory-leak / memory-error detection.
#   default       sanitizer build (ASan+UBSan+LSan) + run the suite  [Bazel gcc]
#   --valgrind    Valgrind memcheck on unit_tests (slower, deeper)    [Nix glibc]
#
# The --valgrind path re-execs inside the Nix `valgrind` devShell and starts the
# program with Nix's glibc, whose debug symbols Valgrind can resolve.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"
# BAZEL_STARTUP_OPTS: e.g. --nohome_rc
read -r -a BAZEL <<< "bazel ${BAZEL_STARTUP_OPTS:-}"

if [ "${1:-}" = "--valgrind" ]; then
  # Enter the devShell once; it sets PA_GLIBC and PA_GLIBC_DEBUG.
  if [ -z "${PA_VALGRIND_SHELL:-}" ]; then
    exec nix develop "$REPO_ROOT#valgrind" --command \
      env PA_VALGRIND_SHELL=1 "$REPO_ROOT/scripts/leakcheck.sh" --valgrind
  fi
  "${BAZEL[@]}" build --config=profile //test_host:unit_tests
  valgrind --leak-check=full --show-leak-kinds=all --errors-for-leak-kinds=definite \
    --error-exitcode=1 --extra-debuginfo-path="$PA_GLIBC_DEBUG/lib/debug" \
    "$PA_GLIBC/lib/ld-linux-x86-64.so.2" --library-path "$PA_GLIBC/lib" \
    bazel-bin/test_host/unit_tests
  echo "Valgrind: no definite leaks/errors (exit 0)."
else
  "${BAZEL[@]}" test --config=asan //test_host:unit_tests
  echo "Sanitizers: clean (ASan+UBSan+LSan)."
fi
