#!/usr/bin/env bash
# Build and run the pa_bench hot-path harness for rough timing (no perf).
#   [N]   iteration count (default 2000000)
# Run inside `nix develop` (or via `nix run .#bench`).
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC="$REPO_ROOT/test_host"
BUILD="$SRC/build-profile"
ITERS="${1:-2000000}"

cmake -B "$BUILD" -S "$SRC" -DPA_PROFILE=ON >/dev/null
cmake --build "$BUILD" --target pa_bench -j >/dev/null
"$BUILD/pa_bench" "$ITERS"
