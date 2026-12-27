#!/usr/bin/env python3
"""Regenerate example/spec/example_spec.pb and example_spec.pb.h using tools/write_example_spec.cpp."""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def main() -> int:
    target = "//tools:write_example_spec"
    # BAZEL_STARTUP_OPTS: e.g. --nohome_rc
    bazel = ["bazel", *os.environ.get("BAZEL_STARTUP_OPTS", "").split()]
    subprocess.check_call([*bazel, "build", target], cwd=ROOT)
    subprocess.check_call([os.path.join(ROOT, "bazel-bin/tools/write_example_spec")], cwd=ROOT)
    spec_dir = os.path.join(ROOT, "example/spec")
    subprocess.check_call(
        ["xxd", "-i", "example_spec.pb", "example_spec.pb.h"],
        cwd=spec_dir,
    )
    print("Updated example/spec/example_spec.pb and example_spec.pb.h")
    return 0


if __name__ == "__main__":
    sys.exit(main())
