#!/usr/bin/env python3
"""Check packed image replay against the scalar rules without a firmware build."""
import os
from pathlib import Path
import subprocess
import tempfile

repo = Path(__file__).resolve().parents[2]
test = Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as scratch:
    binary = Path(scratch) / "packed_image_replay"
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror",
        "-DCROSSINK_ACCELERATED_IMAGES=1",
        "-I", str(test / "stubs"), "-I", str(repo / "lib/GfxRenderer"),
        "-I", str(repo / "lib/ImageOps/include"),
        str(test / "PackedImageReplayTest.cpp"), str(repo / "lib/GfxRenderer/ImagePackedWriter.cpp"),
        str(repo / "lib/ImageOps/src/TilePlanes.cpp"), "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)

    decode = Path(scratch) / "decode_pixel_writer"
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror",
        "-DCROSSINK_ACCELERATED_IMAGES=1",
        "-I", str(test / "stubs"), "-I", str(repo / "lib/Epub/Epub/converters"),
        "-I", str(repo / "lib/GfxRenderer"), "-I", str(repo / "lib/ImageOps/include"),
        str(test / "DecodePixelWriterTest.cpp"), str(repo / "lib/GfxRenderer/ImagePackedWriter.cpp"),
        str(repo / "lib/ImageOps/src/TilePlanes.cpp"), str(repo / "lib/ImageOps/src/BayerDither.cpp"),
        "-o", str(decode),
    ], check=True)
    subprocess.run([str(decode)], check=True)

    bounds = Path(scratch) / "jpeg_sampling_bounds"
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror",
        "-I", str(repo / "lib/Epub/Epub/converters"),
        str(test / "JpegSamplingBoundsTest.cpp"), "-o", str(bounds),
    ], check=True)
    subprocess.run([str(bounds)], check=True)
