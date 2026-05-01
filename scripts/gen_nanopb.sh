#!/usr/bin/env bash
# Regenerate nanopb artifacts from proto/automation_spec.proto into lib/proto_automations/generated/
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
GEN="${PROTOC_GEN_NANOPB:-$(command -v protoc-gen-nanopb || true)}"
if [[ -z "$GEN" ]]; then
  echo "protoc-gen-nanopb not found. Install: pip install --user nanopb" >&2
  exit 1
fi
NANOPB_PROTO="$(python3 -c 'import nanopb, os; print(os.path.join(os.path.dirname(nanopb.__file__), "generator", "proto"))')"
mkdir -p "$ROOT/lib/proto_automations/generated"
protoc --plugin=protoc-gen-nanopb="$GEN" \
  -I"$ROOT/proto" \
  -I"$NANOPB_PROTO" \
  --nanopb_out="$ROOT/lib/proto_automations/generated" \
  "$ROOT/proto/automation_spec.proto"
echo "Generated $ROOT/lib/proto_automations/generated/automation_spec.pb.{h,c}"
