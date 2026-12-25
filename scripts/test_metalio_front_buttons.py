#!/usr/bin/env python3
"""Check real SDL input routing for the Metalio Plus simulator profile."""

import argparse
import json
import os
import struct
import subprocess
import tempfile
from pathlib import Path

from test_chapter_shortcuts import epub

CASES = (
    ("bezel next", "RIGHT", {}, 1),
    ("bezel left reassigned to next", "LEFT", {"frontButtonLeftShort": 2}, 1),
    ("bezel right short press ignored", "RIGHT", {"frontButtonRightShort": 0}, 0),
    ("bezel right reassigned to previous", "RIGHT", {"frontButtonRightShort": 31}, 0),
    ("bezel next with volume shortcuts disabled", "RIGHT", {"sideButtonUpShort": 0, "sideButtonDownShort": 0}, 1),
    ("volume down disabled", "PAGEDOWN", {"sideButtonDownShort": 0}, 0),
    ("volume down with defaults", "PAGEDOWN", {}, 1),
    (
        "migrate reversed reader mapping",
        "LEFT",
        {"readerFrontButtonsEnabled": 1, "readerFrontButtonLeft": 3,
         "readerFrontButtonRight": 2, "sideButtonDownShort": 0},
        1,
    ),
    ("inverted portrait", "LEFT", {"orientation": 2, "frontButtonOrientationAware": 2}, 1),
)


def run(program, name, key, extra, page):
    with tempfile.TemporaryDirectory(prefix="crossink-metalio-buttons-") as tmp:
        root = Path(tmp)
        sd = root / "fs_"
        state = sd / ".crosspoint"
        state.mkdir(parents=True)
        epub(sd / "book.epub")
        settings = {"showBootScreen": False, "shortPwrBtn": 0, **extra}
        (state / "crossink-settings.json").write_text(json.dumps(settings))
        (state / "state.json").write_text(json.dumps({"openEpubPath": "/book.epub", "lastSleepFromReader": True}))
        env = {
            key: value for key, value in os.environ.items()
            if not key.startswith(("CROSSPOINT_SIM_", "CROSSINK_SIMULATOR_SMOKE"))
        }
        env.update(
            SDL_VIDEODRIVER="dummy",
            CROSSPOINT_SIM_SD=str(sd),
            CROSSPOINT_SIM_WAKE_REASON="power",
            CROSSPOINT_SIM_INPUT_SCRIPT=f"2200:{key};3900:HOME;5200:QUIT",
        )
        result = subprocess.run([program], cwd=root, env=env, capture_output=True, text=True, timeout=16)
        output = result.stdout + result.stderr
        assert result.returncode == 0, (name, output[-2400:])
        assert "Entering activity: EpubReader" in output, (name, output[-2400:])
        assert "Entering activity: Home" in output, (name, output[-2400:])
        progress = list(state.glob("epub_*/progress.bin"))
        assert len(progress) == 1, (name, progress, output[-2400:])
        assert struct.unpack_from("<HH", progress[0].read_bytes()) == (0, page), (name, output[-2400:])
        print("PASS:", name, flush=True)


def check_home_from_settings(program):
    with tempfile.TemporaryDirectory(prefix="crossink-metalio-home-") as tmp:
        root = Path(tmp)
        sd = root / "fs_"
        state = sd / ".crosspoint"
        state.mkdir(parents=True)
        # Minimal maps the left bezel button to Settings on Home.
        (state / "crossink-settings.json").write_text(json.dumps({
            "showBootScreen": False, "uiTheme": 5, "homeButtonTapAction": 36, "shortPwrBtn": 0,
        }))
        env = {
            key: value for key, value in os.environ.items()
            if not key.startswith(("CROSSPOINT_SIM_", "CROSSINK_SIMULATOR_SMOKE"))
        }
        env.update(
            SDL_VIDEODRIVER="dummy",
            CROSSPOINT_SIM_SD=str(sd),
            CROSSPOINT_SIM_WAKE_REASON="power",
            CROSSPOINT_SIM_INPUT_SCRIPT="2200:LEFT;3600:HOME;5200:QUIT",
        )
        result = subprocess.run([program], cwd=root, env=env, capture_output=True, text=True, timeout=16)
        output = result.stdout + result.stderr
        assert result.returncode == 0, output[-2400:]
        first_home = output.find("Entering activity: Home")
        settings = output.find("Entering activity: Settings", first_home + 1)
        returned_home = output.find("Entering activity: Home", settings + 1)
        assert 0 <= first_home < settings < returned_home, output[-3000:]
        print("PASS: Home/Reader goes from Global Settings to Home", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=Path, help="Path to the Metalio Plus simulator binary")
    args = parser.parse_args()
    for case in CASES:
        run(args.program.resolve(), *case)
    check_home_from_settings(args.program.resolve())
