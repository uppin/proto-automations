#!/usr/bin/env bash
# Build and run the pa_bench hot-path harness for rough timing (no perf).
#   [N]   iteration count (default 2000000)
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"
# BAZEL_STARTUP_OPTS: e.g. --nohome_rc
read -r -a BAZEL <<< "bazel ${BAZEL_STARTUP_OPTS:-}"
ITERS="${1:-2000000}"

"${BAZEL[@]}" build --config=profile //test_host:pa_bench
bazel-bin/test_host/pa_bench "$ITERS"
