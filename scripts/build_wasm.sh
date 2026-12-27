#!/usr/bin/env bash
# Build the WASM compiler module with Bazel and copy it to wasm/dist, where the npm package expects it.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"

# BAZEL_STARTUP_OPTS: e.g. --nohome_rc
# shellcheck disable=SC2086
bazel ${BAZEL_STARTUP_OPTS:-} build -c opt //wasm:pa_compiler
mkdir -p wasm/dist
for ext in js wasm; do
  install -m 0644 "bazel-bin/wasm/pa_compiler.$ext" "wasm/dist/pa_compiler.$ext"
done
echo "Wrote wasm/dist/pa_compiler.{js,wasm}"
