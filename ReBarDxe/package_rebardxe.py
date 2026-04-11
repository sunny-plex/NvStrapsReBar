#!/usr/bin/env python3
#
# Copyright (c) 2022 xCuri0 <zkqri0@gmail.com>
# SPDX-License-Identifier: MIT
#
import os
import re
import subprocess
import sys

from pefile import PE

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.dirname(SCRIPT_DIR)
EDK2_ROOT = os.path.dirname(REPO_ROOT)
INF_PATH = os.path.join(SCRIPT_DIR, "ReBarDxe.inf")
DSC_PATH = os.path.join(SCRIPT_DIR, "ReBar.dsc")
SHELL = sys.platform == "win32"
IMAGE_DLLCHARACTERISTICS_NX_COMPAT = 0x0100
FFS_GUID = "90d10790-bbfa-404b-873b-5bdb3ada3c56"


def run(command, cwd):
    subprocess.run(command, shell=SHELL, env=os.environ, stderr=sys.stderr, stdout=sys.stdout, cwd=cwd, check=True)


def read_define(path, key):
    pattern = re.compile(rf"^\s*{re.escape(key)}\s*=\s*(.+?)\s*$")

    with open(path, "r", encoding="utf-8") as file:
        for line in file:
            match = pattern.match(line)
            if match:
                return match.group(1)

    raise RuntimeError(f"Missing {key} in {path}")


def require_file(path, description):
    if not os.path.isfile(path):
        raise FileNotFoundError(f"Missing {description}: {path}")


def remove_if_exists(*paths):
    for path in paths:
        try:
            os.remove(path)
        except FileNotFoundError:
            pass


def set_nx_compat_flag(path):
    pe = PE(path)
    pe.OPTIONAL_HEADER.DllCharacteristics |= IMAGE_DLLCHARACTERISTICS_NX_COMPAT
    pe.merge_modified_section_data()
    os.remove(path)
    pe.write(path)


def main():
    buildtype = sys.argv[1].upper() if len(sys.argv) > 1 else os.environ.get("TARGET", "RELEASE").upper()
    target_arch = os.environ.get("TARGET_ARCH", "X64").upper()
    tool_chain_tag = os.environ.get("TOOL_CHAIN_TAG", "VS2019")

    platform_name = read_define(DSC_PATH, "PLATFORM_NAME")
    output_directory = read_define(DSC_PATH, "OUTPUT_DIRECTORY")
    name = read_define(INF_PATH, "BASE_NAME")
    module_guid = read_define(INF_PATH, "FILE_GUID")

    build_output_dir = os.path.join(EDK2_ROOT, output_directory, f"{buildtype}_{tool_chain_tag}", target_arch)
    rebar_dxe = os.path.join(build_output_dir, f"{name}.efi")
    rebar_depex = os.path.join(build_output_dir, platform_name, "ReBarDxe", "ReBarDxe", "OUTPUT", f"{name}.depex")
    pe32_sec = os.path.join(build_output_dir, "pe32.sec")
    name_sec = os.path.join(build_output_dir, "name.sec")
    depex_sec = os.path.join(build_output_dir, "depex.sec")
    ffs_path = os.path.join(build_output_dir, f"{name}.ffs")

    require_file(rebar_dxe, f"{name}.efi")
    require_file(rebar_depex, f"{name}.depex")

    print(f"Build output directory: {build_output_dir}")
    print(f"EFI image: {rebar_dxe}")
    print(f"DEPEX: {rebar_depex}")
    print(f"Module FILE_GUID (INF): {module_guid}")
    print(f"FFS GUID (GenFfs): {FFS_GUID}")

    set_nx_compat_flag(rebar_dxe)
    remove_if_exists(pe32_sec, name_sec, depex_sec, ffs_path)

    try:
        run(["GenSec", "-o", "pe32.sec", os.path.basename(rebar_dxe), "-S", "EFI_SECTION_PE32"], cwd=build_output_dir)
        run(["GenSec", "-o", "name.sec", "-S", "EFI_SECTION_USER_INTERFACE", "-n", name], cwd=build_output_dir)
        run(["GenSec", "-o", "depex.sec", rebar_depex, "-S", "EFI_SECTION_DXE_DEPEX"], cwd=build_output_dir)
        run(
            [
                "GenFfs",
                "-g",
                FFS_GUID,
                "-o",
                os.path.basename(ffs_path),
                "-i",
                "pe32.sec",
                "-i",
                "name.sec",
                "-i",
                "depex.sec",
                "-t",
                "EFI_FV_FILETYPE_DRIVER",
                "--checksum",
            ],
            cwd=build_output_dir,
        )
    finally:
        remove_if_exists(pe32_sec, name_sec, depex_sec)

    print(f"FFS output: {ffs_path}")


if __name__ == "__main__":
    main()