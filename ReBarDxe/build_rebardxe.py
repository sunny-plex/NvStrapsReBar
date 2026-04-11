#!/usr/bin/env python3
#
# Copyright (c) 2022 xCuri0 <zkqri0@gmail.com>
# SPDX-License-Identifier: MIT
#
import os
import re
import subprocess
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.dirname(SCRIPT_DIR)
EDK2_ROOT = os.path.dirname(REPO_ROOT)
PLATFORM_PATH = "NvStrapsReBar/ReBarDxe/ReBar.dsc"
SHELL = sys.platform == "win32"


def run(command, cwd):
    subprocess.run(command, shell=SHELL, env=os.environ, stderr=sys.stderr, stdout=sys.stdout, cwd=cwd, check=True)


def replace_define(path, key, value):
    pattern = re.compile(rf"^(\s*{re.escape(key)}\s*=\s*).*$")

    with open(path, "r", encoding="utf-8") as file:
        lines = file.readlines()

    replaced = False
    for index, line in enumerate(lines):
        if pattern.match(line):
            lines[index] = f"{key} = {value}\n"
            replaced = True

    if not replaced:
        raise RuntimeError(f"Missing {key} in {path}")

    with open(path, "w", encoding="utf-8") as file:
        file.writelines(lines)


def sync_target_txt(buildtype, target_arch, tool_chain_tag):
    target_txt = os.path.join(EDK2_ROOT, "Conf", "target.txt")
    replace_define(target_txt, "TARGET", buildtype)
    replace_define(target_txt, "TARGET_ARCH", target_arch)
    replace_define(target_txt, "TOOL_CHAIN_TAG", tool_chain_tag)


def main():
    buildtype = sys.argv[1].upper() if len(sys.argv) > 1 else os.environ.get("TARGET", "RELEASE").upper()
    target_arch = os.environ.get("TARGET_ARCH", "X64").upper()
    tool_chain_tag = os.environ.get("TOOL_CHAIN_TAG", "VS2019")

    if len(sys.argv) > 2:
        print("Synchronizing Conf/target.txt with current build settings")
        sync_target_txt(buildtype, target_arch, tool_chain_tag)

    print(f"EDK2_ROOT: {EDK2_ROOT}")
    print(f"PLATFORM_PATH: {PLATFORM_PATH}")
    print(f"TARGET: {buildtype}")
    print(f"TARGET_ARCH: {target_arch}")
    print(f"TOOL_CHAIN_TAG: {tool_chain_tag}")

    run(
        [
            "build",
            "-a",
            target_arch,
            "-b",
            buildtype,
            "-t",
            tool_chain_tag,
            f"--platform={PLATFORM_PATH}",
        ],
        cwd=EDK2_ROOT,
    )


if __name__ == "__main__":
    main()