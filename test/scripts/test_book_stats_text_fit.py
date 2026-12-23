"""Measure the actual built-in Inter faces against narrow reading-stats cells."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix="crossink-stats-font-fit-") as directory:
    binary = Path(directory) / "test"
    subprocess.run([
        "c++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-Wno-missing-field-initializers",
        "-I", str(root / "src/activities/reader"),
        "-I", str(root / "lib/EpdFont"), "-I", str(root / "lib/Utf8"),
        str(root / "lib/EpdFont/EpdFont.cpp"), str(root / "lib/Utf8/Utf8.cpp"),
        str(root / "test/book_stats_text_fit/BookStatsTextFitTest.cpp"),
        "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)
print("Reading stats fit: actual Inter metrics, six safe widths, full duration and safe wrap")
