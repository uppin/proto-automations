#!/bin/bash
# Bootstrap a worktree: verify toolchain and run a test build.
# Intended to run from the repo root (or a worktree root).

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

cd "$REPO_ROOT"

echo "Checking Bazel…"
if ! command -v bazel &> /dev/null; then
  echo "Error: bazel not found in PATH" >&2
  echo "Install Bazelisk: brew install bazelisk (macOS) or https://github.com/bazelbuild/bazelisk/releases" >&2
  exit 1
fi

echo "Building and running host tests…"
# BAZEL_STARTUP_OPTS: e.g. --nohome_rc
# shellcheck disable=SC2086
bazel ${BAZEL_STARTUP_OPTS:-} test //test_host/...

echo "✓ Worktree setup complete"
