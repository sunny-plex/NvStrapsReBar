#!/usr/bin/env python3
#
# Copyright (c) 2022 xCuri0 <zkqri0@gmail.com>
# SPDX-License-Identifier: MIT
#
import os
import subprocess
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))


def run_python(script_name, args):
    subprocess.run(
        [sys.executable, os.path.join(SCRIPT_DIR, script_name), *args],
        check=True,
        cwd=SCRIPT_DIR,
        env=os.environ,
        stderr=sys.stderr,
        stdout=sys.stdout,
    )


def main():
    buildtype = sys.argv[1].upper() if len(sys.argv) > 1 else os.environ.get("TARGET", "RELEASE").upper()
    build_args = sys.argv[1:] if len(sys.argv) > 1 else [buildtype]

    print("== Stage 1/2: build ReBarDxe ==")
    run_python("build_rebardxe.py", build_args)

    print("== Stage 2/2: package NvStrapsReBar.ffs ==")
    run_python("package_rebardxe.py", [buildtype])

    print("Finished")


if __name__ == "__main__":
    main()