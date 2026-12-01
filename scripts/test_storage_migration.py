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


def boot(program, card, **options):
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", CROSSPOINT_SIM_INPUT_SCRIPT="2500:QUIT", **options)
    result = subprocess.run([program], cwd=card, env=env, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=15)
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
    assert "Storage migration incomplete" in boot(program, card)
    assert not (new / ".storage-v1").exists() and snapshot(old) == source
    obstacle.rmdir()

    log = boot(program, card, CROSSINK_SIMULATOR_MIGRATED_BOOK=book)
    assert "bookmark=Chapter 2; clipping=A saved excerpt with café.; book seconds=1500; global seconds=7200" in log, log
    assert "Importing legacy reading data" in log and (new / ".storage-v1").read_bytes() == b"\1", log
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
    assert "Importing legacy reading data" not in log and "index: 3 " in log, log
    assert not (new / bookmark).exists() and snapshot(old) == source
    print("PASS: mixed card, failed import and retry, both progress slots, reader resume, bookmarks, "
          "clippings, global/book/daily/session stats, destination precedence, legacy tree unchanged")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--program", type=Path, default=ROOT / ".pio/build/simulator/program")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="crossink-mixed-card-") as directory:
        run(args.program.resolve(), Path(directory))
