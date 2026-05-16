#!/usr/bin/env bash
# Regenerate nanopb artifacts from proto/automation_spec.proto into lib/proto_automations/generated/
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
NANOPB_GEN="$(python3 -c 'import nanopb, os; print(os.path.join(os.path.dirname(nanopb.__file__), "generator"))' 2>/dev/null || true)"
if [[ -z "$NANOPB_GEN" ]]; then
  echo "nanopb Python package not found. Install: pip install --user nanopb" >&2
  exit 1
fi
mkdir -p "$ROOT/lib/proto_automations/generated"
python3 "$NANOPB_GEN/nanopb_generator.py" \
  -I "$ROOT/proto" \
  -D "$ROOT/lib/proto_automations/generated" \
  -f "$ROOT/proto/automation_spec.options" \
  "$ROOT/proto/automation_spec.proto"
echo "Generated $ROOT/lib/proto_automations/generated/automation_spec.pb.{h,c}"
