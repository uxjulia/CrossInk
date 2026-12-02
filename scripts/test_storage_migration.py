#!/usr/bin/env python3
"""Boot the real simulator against a mixed card, interrupt import and check both roots."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import time
import zlib

from test_web_rename_state import ROOT, cache_path, native_hashes, store_fixture, store_path


def snapshot(root):
    return {p.relative_to(root): (p.stat().st_mtime_ns, None if p.is_dir() else hashlib.sha256(p.read_bytes()).digest())
            for p in [root, *root.rglob("*")]}


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def slot(spine, seq):
    record = struct.pack("<HHHIBBI", spine, 0, 5, 0, 0xC5, 0, seq)
    return record + struct.pack("<I", zlib.crc32(record))


def boot(program, card, script="2500:QUIT", **options):
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", CROSSPOINT_SIM_INPUT_SCRIPT=script, **options)
    result = subprocess.run([program], cwd=card, env=env, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=25)
    log = result.stdout.decode(errors="replace")
    assert result.returncode == 0, log
    return log


def run(program, card):
    sd = card / "fs_"
    old, new = sd / ".crosspoint", sd / ".crossink"
    book = "/books/Mixed.epub"
    hashes = native_hashes(card, [book])
    own = cache_path(book, "epub", hashes).name
    foreign = f"epub_{hashes[book]}"
    bookmark = store_path(book, "epub").relative_to(".crossink")
    clip = store_path(book, "epub", True).relative_to(".crossink")
    global_stats = struct.pack("<BIII", 1, 21, 7200, 240)
    book_stats = struct.pack("<BHII", 1, 3, 1500, 42)
    files = {
        f"{own}/progress_percent.bin": struct.pack("<IBH", 0x45505250, 1, 4250),
        f"{own}/progress.bin": slot(1, 2),
        f"{own}/progress.bin.bak": slot(3, 3),
        f"{own}/stats.bin": book_stats,
        str(bookmark): store_fixture(book),
        str(clip): store_fixture(book, True),
        "global_stats.bin": global_stats,
        "daily_reading/counter_id.bin": b"historic daily identity",
        "reading_sessions/pending.bin": b"queued session",
        f"{foreign}/book.bin": struct.pack("<BIHH5I", 10, 29, 0, 0, 0, 0, 0, 0, 0),
        f"{foreign}/progress.bin": struct.pack("<HHH", 0, 0, 1),
        f"{foreign}/sections/0.bin": b"CrossPoint pagination",
        f"{own}/layout/0/1.bin": b"discard cached layout",
        f"clippings/{foreign}.bin": store_fixture(book, True),
        "crossink-settings.json": b'{"fontSize":2}',
        "settings.json": b'{"fontSize":0}',
        "opds.json": b'{"servers":[]}',
        "unknown.txt": b"foreign data",
        "bookmark-sync/123": b"saved bookmark sync ledger",
        "bookmark-sync/456.moving": b"1",
        "bookmark-sync/123.bak": b"earlier bookmark sync ledger",
        "bookmark-sync/reply.tmp": b"discard temporary response",
        "xfer/destination": b"/restored.epub",
        "xfer/previous": b"book parked during an interrupted replacement",
        "plugins/epub_123/readme.txt": b"installed plugin",
        "languages/foreign.yaml": b"CrossPoint language",
        "hyphenation/foreign.cphyph": b"CrossPoint hyphenation",
        "epub_123/progress.bin": slot(0, 100),
        "epub_123/progress.bin.bak": slot(1, 101),
    }
    for rel, data in files.items():
        write(old / rel, data)
    preserved = new / "languages/manual.yaml"
    write(preserved, b"existing language")
    original_slot = new / "epub_123/progress.bin"
    write(original_slot, slot(2, 1))
    # A directory where a file must be published produces a repeatable I/O failure.
    obstacle = new / "opds.json"
    obstacle.mkdir()
    source = snapshot(old)
    # No input: the prompt can remain onscreen indefinitely without touching saved data.
    log = boot(program, card)
    assert "Show migration prompt" in log and "Migrating legacy" not in log, log
    assert not (new / "crossink-settings.json").exists()
    log = boot(program, card, "500:POWER:900;1700:ENTER;2600:QUIT",
               CROSSPOINT_SIM_INPUT_SCRIPT_AFTER_WAKE="1100:QUIT")
    assert "Sleeping from migration screen" in log and log.count("Show migration prompt") == 2, log
    assert not (new / ".storage-v1.choice").exists() and not (new / "crossink-settings.json").exists()
    start = "500:DOWN;800:ENTER;2000:QUIT"
    log = boot(program, card, start)
    assert "Migration incomplete" in log, log
    assert not (new / ".storage-v1").exists() and snapshot(old) == source
    obstacle.rmdir()

    log = boot(program, card)
    assert "Resume migration prompt" in log and "Migrating legacy" not in log, log
    log = boot(program, card, "500:DOWN;800:ENTER;1800:ENTER;3500:QUIT",
               CROSSPOINT_SIM_INPUT_SCRIPT_AFTER_REBOOT="2000:QUIT", CROSSINK_SIMULATOR_MIGRATED_BOOK=book)
    assert "Migration complete" in log, log
    assert "bookmark=Chapter 2; clipping=A saved excerpt with café.; book seconds=1500; global seconds=7200" in log, log
    assert "Migrating legacy reading data" in log and (new / ".storage-v1").read_bytes() == b"\1", log
    assert snapshot(old) == source
    for rel in (bookmark, clip, "bookmark-sync/456.moving", f"{own}/progress_percent.bin", f"{own}/progress.bin", f"{own}/progress.bin.bak"):
        assert (new / rel).read_bytes() == files[str(rel)], rel
    assert any(p.read_bytes() == book_stats for p in (new / own).glob("stats*.bin"))
    assert any(p.read_bytes() == global_stats for p in new.glob("global_stats*.bin"))
    assert any(p.read_bytes() == b"queued session" for p in new.glob("reading_sessions*/pending.bin"))
    assert any(p.read_bytes() == b"historic daily identity" for p in new.glob("daily_reading*/counter_id.bin"))
    assert (new / "plugins/epub_123/readme.txt").read_bytes() == b"installed plugin"
    assert (new / "bookmark-sync/123").read_bytes() == files["bookmark-sync/123"]
    assert (new / "bookmark-sync/123.bak").read_bytes() == files["bookmark-sync/123.bak"]
    assert not (new / "bookmark-sync/reply.tmp").exists()
    assert (sd / "restored.epub").read_bytes() == files["xfer/previous"]
    assert preserved.read_bytes() == b"existing language"
    assert original_slot.read_bytes() == slot(2, 1) and not original_slot.with_suffix(".bin.bak").exists()
    for rel in ("unknown.txt", "languages/foreign.yaml", "hyphenation/foreign.cphyph", f"{foreign}/book.bin", f"{foreign}/sections", f"{own}/layout", f"clippings/{foreign}.bin"):
        assert not (new / rel).exists(), rel

    # Open the actual EPUB. The newest valid slot is spine 3, while CrossPoint was on spine 0.
    target = sd / book.lstrip("/")
    target.parent.mkdir(parents=True)
    shutil.copyfile(ROOT / "test/epubs/test_br_section_break.epub", target)
    write(new / "state.json", json.dumps(dict(openEpubPath=book, lastSleepFromReader=True)).encode())
    (new / bookmark).unlink()
    log = boot(program, card)
    assert "Migrating legacy reading data" not in log and "index: 3 " in log, log
    assert not (new / bookmark).exists() and snapshot(old) == source
    print("PASS: mixed card, failed import and retry, both progress slots, reader resume, bookmarks, "
          "clippings, global/book/daily/session stats, destination precedence, legacy tree unchanged")


def test_later(program, card):
    old, new = card / "fs_/.crosspoint", card / "fs_/.crossink"
    write(old / "crossink-settings.json", b'{"fontSize":2}')
    write(old / "plugins/demo/notes.txt", b"original")
    log = boot(program, card, "500:ENTER;1000:ENTER;2000:QUIT",
               CROSSPOINT_SIM_INPUT_SCRIPT_AFTER_REBOOT="1500:QUIT")
    assert (new / ".storage-v1.choice").read_bytes() == b"D" and "Entering activity: Home" in log, log
    assert not (new / "plugins/demo/notes.txt").exists()
    write(new / "crossink-settings.json", b'{"fontSize":16,"uiTheme":0}')
    # Home -> Settings -> System tab -> second-last row (Data Migration).
    keys = ["UP", "ENTER", "ENTER", "ENTER", "ENTER", "UP", "UP", "ENTER"]
    script = ";".join(f"{900 + i * 450}:{key}" for i, key in enumerate(keys))
    log = boot(program, card, script + ";5500:QUIT",
               CROSSPOINT_SIM_INPUT_SCRIPT_AFTER_REBOOT="700:DOWN;1000:ENTER;2300:QUIT")
    assert "Entering activity: Settings" in log and "Migration complete" in log, log
    assert (new / "plugins/demo/notes.txt").read_bytes() == b"original"
    assert json.loads((new / "crossink-settings.json").read_text())["fontSize"] == 16
    print("PASS: Later opens Home, Settings > System starts Data Migration and preserves current settings")


def test_interruption(program, card):
    old, new = card / "fs_/.crosspoint", card / "fs_/.crossink"
    payload = bytes(range(256)) * 65536
    write(old / "plugins/test/payload", payload)
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", CROSSPOINT_SIM_INPUT_SCRIPT="400:DOWN;650:ENTER")
    process = subprocess.Popen([program], cwd=card, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        # Cut power during a real file copy before the staging file is published.
        deadline = time.monotonic() + 8
        staging = new / ".storage-v1.part"
        while not staging.exists() or staging.stat().st_size < 32768:
            assert process.poll() is None and time.monotonic() < deadline
            time.sleep(0.005)
    finally:
        process.kill()
        process.wait()
    assert not (new / ".storage-v1").exists() and not (new / "plugins/test/payload").exists()
    log = boot(program, card)
    assert "Resume migration prompt" in log and "Migrating legacy" not in log, log
    log = boot(program, card, "400:DOWN;650:ENTER;8000:QUIT")
    assert "Migration complete" in log and (new / "plugins/test/payload").read_bytes() == payload, log
    assert (old / "plugins/test/payload").read_bytes() == payload
    print("PASS: interrupted mid-copy, explicit Resume, verified original and destination")


def test_directory_error(program, card):
    sd = card / "fs_"
    sd.mkdir()
    # A failed stat during real simulator directory iteration represents an unreadable entry.
    (sd / ".crosspoint").symlink_to(sd / "unavailable")
    log = boot(program, card)
    assert "directory entry failed" in log and "Entering activity: DataMigration" in log, log
    assert "Entering activity: Home" not in log and not (sd / ".crossink/crossink-settings.json").exists()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--program", type=Path, default=ROOT / ".pio/build/simulator/program")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="crossink-mixed-card-") as directory:
        for name, scenario in (("first-boot", run), ("settings", test_later), ("resume", test_interruption),
                               ("directory-error", test_directory_error)):
            card = Path(directory) / name
            card.mkdir()
            scenario(args.program.resolve(), card)
