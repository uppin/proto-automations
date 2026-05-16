#!/bin/bash
# Bootstrap a worktree: verify toolchain and run a test build.
# Intended to run from the repo root (or a worktree root).

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

cd "$REPO_ROOT"

echo "Checking CMake…"
if ! command -v cmake &> /dev/null; then
  echo "Error: CMake not found in PATH" >&2
  echo "Install: brew install cmake (macOS) or apt install cmake (Linux)" >&2
  exit 1
fi
echo "  cmake $(cmake --version 2>&1 | head -1)"

echo "Verifying build (host tests)…"
cd test_host
cmake -B build -S . --log-level=ERROR
cmake --build build --parallel

echo "Running tests…"
ctest --test-dir build --output-on-failure

echo "✓ Worktree setup complete"
