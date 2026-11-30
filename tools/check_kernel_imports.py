#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors
"""Check that a linked title imports only what the stock retail kernel exports.

usage: check_kernel_imports.py LLVM_READOBJ MAIN_EXE [--debug-kernel]

The stock retail kernels (1.0.4627.1, 1.0.5838.1) export ordinals 1 to 366, except DbgLoadImageSymbols (7) and
DbgUnLoadImageSymbols (11), which only the debug kernel has, as it has 374 to 378 (MmDbg...). A title that imports any
other ordinal does not load on a retail console. --debug-kernel allows the debug kernel's ordinals too.
Exits 1 and names the ordinals when a title imports one it may not.
"""
import re
import subprocess
import sys

RETAIL = set(range(1, 367)) - {7, 11}
DEBUG_ONLY = {7, 11} | set(range(374, 379))


def main():
    arguments = [argument for argument in sys.argv[1:] if not argument.startswith("--")]
    if len(arguments) != 2:
        sys.exit(__doc__.split("\n\n")[1])
    readobj, executable = arguments
    allowed = RETAIL | (DEBUG_ONLY if "--debug-kernel" in sys.argv else set())
    listing = subprocess.run([readobj, "--coff-imports", executable], capture_output=True, text=True, timeout=60, check=True).stdout
    imported = set()
    in_kernel = False
    for line in listing.splitlines():
        name = re.match(r"\s*Name: (\S+)", line)
        if name:
            in_kernel = name.group(1).lower() == "xboxkrnl.exe"
            continue
        ordinal = re.match(r"\s*Symbol:.*\((\d+)\)", line)
        if in_kernel and ordinal:
            imported.add(int(ordinal.group(1)))
    other = re.findall(r"^\s*Name: (\S+)", listing, re.MULTILINE)
    foreign = [library for library in other if library.lower() != "xboxkrnl.exe"]
    refused = sorted(imported - allowed)
    if refused or foreign:
        if refused:
            print(f"{executable}: imports kernel ordinals the retail kernel does not export: {refused}", file=sys.stderr)
        if foreign:
            print(f"{executable}: imports from libraries other than xboxkrnl.exe: {foreign}", file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
