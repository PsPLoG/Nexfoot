#!/usr/bin/env python3
"""Build and run the artwork host tests (tools/art_test) with AddressSanitizer.

Compiles apps/spp_and_le/examples/trans_data/md400_art.c unchanged for the PC
with mocked raw flash, then checks random valid bundles pixel by pixel against
a reference decoder and uploads corrupted bundles. Exit status 0 means pass.

Usage: python tools/art_test.py [valid_bundles] [corrupted_bundles]
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TEST = ROOT / "tools" / "art_test"
APP = ROOT / "apps" / "spp_and_le" / "examples" / "trans_data"
OUT = TEST / "build"
EXE = OUT / ("art_test.exe" if os.name == "nt" else "art_test")


def build() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    if os.name == "nt":
        cmd = ["cmd", "/c", str(TEST / "build.bat"), str(OUT)]
    else:
        cc = os.environ.get("CC") or shutil.which("clang") or shutil.which("cc")
        if not cc:
            sys.exit("no C compiler found (set CC)")
        cmd = [cc, "-std=c11", "-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
               f"-I{APP}", "-o", str(EXE), str(TEST / "art_test.c"), str(APP / "md400_art.c")]
    result = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
    if result.returncode != 0 or not EXE.exists():
        print(result.stdout + result.stderr)
        sys.exit("art_test build failed")


def main() -> int:
    build()
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0:halt_on_error=1")
    return subprocess.run([str(EXE), *sys.argv[1:]], env=env).returncode


if __name__ == "__main__":
    sys.exit(main())
