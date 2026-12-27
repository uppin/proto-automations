#!/usr/bin/env python3
"""Regenerate demo_heltec/spec/demo_spec.pb and demo_spec.pb.h using tools/write_demo_spec.cpp."""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def main() -> int:
    target = "//tools:write_demo_spec"
    # BAZEL_STARTUP_OPTS: e.g. --nohome_rc
    bazel = ["bazel", *os.environ.get("BAZEL_STARTUP_OPTS", "").split()]
    subprocess.check_call([*bazel, "build", target], cwd=ROOT)
    subprocess.check_call([os.path.join(ROOT, "bazel-bin/tools/write_demo_spec")], cwd=ROOT)
    spec_dir = os.path.join(ROOT, "demo_heltec/spec")
    subprocess.check_call(
        ["xxd", "-i", "demo_spec.pb", "demo_spec.pb.h"],
        cwd=spec_dir,
    )
    print("Updated demo_heltec/spec/demo_spec.pb and demo_spec.pb.h")
    return 0


if __name__ == "__main__":
    sys.exit(main())
