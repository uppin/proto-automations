#!/usr/bin/env python3
"""Regenerate example/spec/example_spec.pb and example_spec.pb.h using tools/write_example_spec.cpp."""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def main() -> int:
    cc = os.environ.get("CXX", "g++")
    tmp = "/tmp/write_example_spec.bin"
    cmd = [
        cc,
        "-std=c++17",
        "-I",
        os.path.join(ROOT, "lib/proto_automations/generated"),
        "-I",
        os.path.join(ROOT, "lib/proto_automations/third_party/nanopb"),
        "-DPB_FIELD_32BIT",
        "-DPB_ENABLE_MALLOC",
        os.path.join(ROOT, "tools/write_example_spec.cpp"),
        os.path.join(ROOT, "lib/proto_automations/generated/automation_spec.pb.c"),
        os.path.join(ROOT, "lib/proto_automations/third_party/nanopb/pb_encode.c"),
        os.path.join(ROOT, "lib/proto_automations/third_party/nanopb/pb_decode.c"),
        os.path.join(ROOT, "lib/proto_automations/third_party/nanopb/pb_common.c"),
        "-o",
        tmp,
    ]
    subprocess.check_call(cmd, cwd=ROOT)
    subprocess.check_call([tmp], cwd=ROOT)
    spec_dir = os.path.join(ROOT, "example/spec")
    subprocess.check_call(
        ["xxd", "-i", "example_spec.pb", "example_spec.pb.h"],
        cwd=spec_dir,
    )
    print("Updated example/spec/example_spec.pb and example_spec.pb.h")
    return 0


if __name__ == "__main__":
    sys.exit(main())
