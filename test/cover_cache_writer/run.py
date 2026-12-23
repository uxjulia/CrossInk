#!/usr/bin/env python3
import os
from pathlib import Path
import subprocess
import tempfile

repo = Path(__file__).resolve().parents[2]
test = Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as scratch:
    binary = Path(scratch) / "cover_cache_writer"
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-I", str(test / "stubs"), "-I", str(repo / "test/pxc_v2/stubs"),
        "-I", str(repo / "lib/FsHelpers"),
        str(test / "CoverCacheWriterTest.cpp"), "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)
