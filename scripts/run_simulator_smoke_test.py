#!/usr/bin/env python3
"""Build and run the simulator smoke test against an isolated fs_ directory."""

from __future__ import annotations

import argparse
import copy
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_BOOK = ROOT / "test" / "epubs" / "test_reader_rendering_matrix.epub"
CRASH_PATTERNS = (
    "std::bad_alloc",
    "terminating due to uncaught exception",
    "Assertion failed",
    "Segmentation fault",
    "AddressSanitizer",
    "UndefinedBehaviorSanitizer",
)
THEMES = {
    "classic": 0,
    "lyra": 1,
    "lyra-extended": 2,
    "lyra_extended": 2,
    "lyra3": 2,
    "lyra-3-covers": 2,
    "roundedraff": 3,
    "rounded-raff": 3,
    "lyra-carousel": 4,
    "lyra_carousel": 4,
    "carousel": 4,
    "dashboard": 6,
    "cover-grid": 7,
}


def dictzip_bytes(data: bytes, chunk_length: int = 60000) -> bytes:
    """Create a real dictzip RA fixture with independently readable chunks."""
    compressor = zlib.compressobj(wbits=-15)
    chunks = [compressor.compress(data[pos:pos + chunk_length]) + compressor.flush(zlib.Z_FULL_FLUSH)
              for pos in range(0, len(data), chunk_length)]
    table = struct.pack("<HHH", 1, chunk_length, len(chunks))
    table += b"".join(struct.pack("<H", len(chunk)) for chunk in chunks)
    extra = b"RA" + struct.pack("<H", len(table)) + table
    return (b"\x1f\x8b\x08\x04" + b"\0" * 6 + struct.pack("<H", len(extra)) + extra
            + b"".join(chunks) + compressor.flush(zlib.Z_FINISH)
            + struct.pack("<II", zlib.crc32(data), len(data)))


def program_path(env_name: str) -> Path:
    build_dir = Path(os.environ.get("PLATFORMIO_BUILD_DIR", ROOT / ".pio" / "build"))
    return build_dir / env_name / "program"


def build_simulator(env_name: str) -> None:
    print(f"Building {env_name} simulator...", flush=True)
    proc = subprocess.run(["pio", "run", "-e", env_name, "-j1"], cwd=ROOT)
    if proc.returncode != 0:
        raise SystemExit(proc.returncode)


def prepare_fs(temp_root: Path, book: Path) -> str:
    books_dir = temp_root / "fs_" / "books"
    books_dir.mkdir(parents=True, exist_ok=True)

    target = books_dir / book.name
    shutil.copy2(book, target)
    return f"/books/{book.name}"


def prepare_css_scope_fixture(temp_root: Path) -> Path:
    """Chapters use the same paragraph class, with conflicting and unlinked CSS."""
    target = temp_root / "stylesheet-scope.epub"
    files = ("base.css", "late sheet.css")
    orders = (("base.css",), ("base.css", "late%20sheet.css"), ("late%20sheet.css", "base.css"), ())
    manifest = "".join(f'<item id="c{i}" href="Text/c{i}.xhtml" media-type="application/xhtml+xml"/>' for i in range(4))
    spine = "".join(f'<itemref idref="c{i}"/>' for i in range(4))
    with zipfile.ZipFile(target, "w", compression=zipfile.ZIP_DEFLATED) as out:
        out.writestr("mimetype", "application/epub+zip", compress_type=zipfile.ZIP_STORED)
        out.writestr("META-INF/container.xml", '<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container">'
                    '<rootfiles><rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/>'
                    '</rootfiles></container>')
        out.writestr("OEBPS/content.opf", '<package xmlns="http://www.idpf.org/2007/opf" version="3.0">'
                    '<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>Stylesheet Scope</dc:title>'
                    '<dc:language>en</dc:language></metadata><manifest>' + manifest +
                    '<item id="a" href="Styles/base.css" media-type="text/css"/>'
                    '<item id="b" href="Styles/late%20sheet.css" media-type="text/css"/>'
                    '</manifest><spine>' + spine + '</spine></package>')
        out.writestr("OEBPS/Styles/" + files[0], "p.same { font-style: italic; font-weight: normal }")
        out.writestr("OEBPS/Styles/" + files[1], "p.same { font-style: normal; font-weight: bold }")
        for i, order in enumerate(orders):
            links = "".join(f'<link rel="stylesheet" href="../Styles/./{name}"/>' for name in order)
            inline = ' style="font-style: italic"' if not order else ""
            # Place one chapter's link list beyond the 16 KiB staged input prefix.
            head_padding = "<!--" + " " * 20000 + "-->" if i == 2 else ""
            filler = "<p>Ordinary text for staged reading.</p>" * 2700 if i == 2 else ""
            out.writestr(f"OEBPS/Text/c{i}.xhtml", '<html xmlns="http://www.w3.org/1999/xhtml"><head>'
                        f'{head_padding}{links}</head><body><p class="same"{inline}>Scopecheck</p>{filler}</body></html>')
    return target


def prepare_css_retry_fixtures(temp_root: Path, book: Path) -> tuple[Path, Path, str]:
    """Make a source-read failure fixture and its repaired version for partial CSS retries."""
    with zipfile.ZipFile(book) as source:
        css_names = [name for name in source.namelist() if name.lower().endswith(".css")]
        opf_names = [name for name in source.namelist() if name.lower().endswith(".opf")]
        if not css_names or not opf_names:
            raise ValueError("--css-toggle needs an EPUB with a stylesheet and package document")
        opf_name = opf_names[0]
        css_href = "styles/smoke-retry-extra.css"
        css_path = (Path(opf_name).parent / css_href).as_posix()
        package = source.read(opf_name).decode("utf-8")
        if "</manifest>" not in package:
            raise ValueError("--css-toggle package document has no manifest")
        package = package.replace(
            "</manifest>",
            f'<item id="smoke-retry-extra" href="{css_href}" media-type="text/css"/>\n  </manifest>',
            1,
        ).encode("utf-8")
        extra_rules = "".join(
            f".smoke-retry-{index:04d} {{ font-size: 12px; }}\n" for index in range(900)
        ).encode("ascii")

        def write_fixture(path: Path, include_extra_css: bool) -> None:
            with zipfile.ZipFile(path, "w") as target:
                for info in source.infolist():
                    payload = package if info.filename == opf_name else source.read(info.filename)
                    target.writestr(copy.copy(info), payload)
                if include_extra_css:
                    target.writestr(css_path, extra_rules)

        failed_path = temp_root / "css-retry-failed.epub"
        repaired_path = temp_root / "css-retry-repaired.epub"
        write_fixture(failed_path, include_extra_css=False)
        write_fixture(repaired_path, include_extra_css=True)
    return failed_path, repaired_path, css_path


def prepare_asset_mock(temp_root: Path, snapshot: str | None, hyphenation_only: bool = False) -> Path:
    """Copy immutable producer bytes into a disposable mock, or make local fixtures.

    Preserve full snapshot paths for companions and provide scoped translation
    discovery for the running firmware. Never mutate
    the supplied snapshot and never qualify TLS/publication with this transport.
    """
    mock = temp_root / "asset-http-mock"
    mock.mkdir()
    if snapshot:
        source = Path(snapshot).resolve()
        if source.is_file():
            source = source.parent
        if not (source / "snapshot.json").is_file():
            raise ValueError("--asset-snapshot must name one snapshot directory or snapshot.json")
        kinds = (("hyphenation", "cphyph"),) if hyphenation_only else (("hyphenation", "cphyph"), ("translation", "yaml"))
        for kind, extension in kinds:
            filename = "hyphenation-v2.json" if kind == "hyphenation" else f"{kind}.json"
            catalog_file = source / "catalogs" / "stable" / filename
            if kind == "hyphenation" and not catalog_file.is_file():
                # Archived fixtures predate extended catalog discovery. Adapt
                # protocol version only; leave their payloads and digests intact.
                catalog_file = catalog_file.with_name("hyphenation.json")
            catalog_data = catalog_file.read_bytes()
            catalog = json.loads(catalog_data)
            if kind == "hyphenation" and catalog_file.name == "hyphenation.json":
                catalog["schema"] = 2
                catalog_data = json.dumps(catalog, ensure_ascii=False, separators=(",", ":")).encode()
            for entry in catalog["entries"]:
                if not re.fullmatch(r"[0-9a-f]{64}", entry["sha256"]) or not 0 < entry["bytes"] <= 262144:
                    raise ValueError("Snapshot contains an invalid digest or payload size")
                payload = source / kind / f"{entry['sha256']}.{extension}"
                data = payload.read_bytes()
                if len(data) != entry["bytes"] or hashlib.sha256(data).hexdigest() != entry["sha256"]:
                    raise ValueError(f"Snapshot payload mismatch: {payload}")
                destination = mock / "snapshots" / catalog["revision"] / kind / payload.name
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(payload, destination)
            (mock / filename).write_bytes(catalog_data)
        # Derive each recipient closure from both exact indexes, including
        # opaque source archives. This fixture validator never approves a release.
        indexes = {}
        for name in ("notices.json", "sources.json"):
            raw = (source / name).read_bytes()
            if not 0 < len(raw) <= 2097152:
                raise ValueError("Companion index exceeds bound")
            indexes[name] = json.loads(raw)
        for kind, _ in kinds:
            filename = "hyphenation-v2.json" if kind == "hyphenation" else f"{kind}.json"
            catalog = json.loads((mock / filename).read_bytes())
            prefix = f"snapshots/{catalog['revision']}/"
            for name in indexes:
                target = mock / prefix / name
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(source / name, target)
            for entry in catalog["entries"]:
                references = {}
                total = 0
                for index in indexes.values():
                    files = index[kind][entry["code"]]["files"]
                    if not 0 < len(files) <= 16:
                        raise ValueError("Selected companion list exceeds bound")
                    for ref in files:
                        path = ref["path"]
                        if (len(path) > 240 or not path.startswith(prefix + "source/") or
                            not re.fullmatch(r"[A-Za-z0-9._/-]+", path) or
                            any(part in ("", ".", "..") for part in path.split("/")) or
                            not re.fullmatch(r"[0-9a-f]{64}", ref["sha256"]) or
                            not 0 < ref["bytes"] <= 2097152):
                            raise ValueError("Invalid companion reference")
                        total += ref["bytes"]
                        if path in references and references[path] != ref:
                            raise ValueError("Conflicting companion references")
                        references[path] = ref
                if len(references) > 32 or total > 8388608:
                    raise ValueError("Companion closure exceeds bound")
                expected = temp_root / "asset-expected" / f"{kind}-{entry['code']}.txt"
                expected.parent.mkdir(exist_ok=True)
                lines = []
                for path, ref in references.items():
                    original = source / path.removeprefix(prefix)
                    data = original.read_bytes()
                    if len(data) != ref["bytes"] or hashlib.sha256(data).hexdigest() != ref["sha256"]:
                        raise ValueError(f"Companion mismatch: {original}")
                    target = mock / path
                    target.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(original, target)
                    lines.append(path.removeprefix(prefix))
                expected.write_text("\n".join([*lines, "notices.json", "sources.json"]) + "\n")
        print(f"Asset smoke uses copied, unpublished snapshot and complete indexed companions: {source}", flush=True)
    else:
        from generate_language_template import generate
        from package_hyphenation_v2 import CODES, artifacts as hyphenation_artifacts
        packs = hyphenation_artifacts()
        generated = generate("simulator-local-fixture")
        contract = json.loads(generated["language-template.json"])
        common = {"schema": 1, "channel": "stable", "revision": contract["sourceCommit"],
                  "format": 1, "requires": 0, "notices": "notices.json", "sources": "sources.json"}
        hyphenation = dict(common, schema=2, kind="hyphenation", entries=[])
        for code in CODES:
            data = packs[f".crossink/hyphenation/hyph-{code}.cphyph"]
            digest = hashlib.sha256(data).hexdigest()
            (mock / f"{digest}.cphyph").write_bytes(data)
            hyphenation["entries"].append({"code": code, "bytes": len(data), "sha256": digest})
        translation = dict(common, kind="translation", source=contract["englishSourceSha256"],
                           keyset=contract["keysetSha256"], entries=[])
        for language in contract["languages"]:
            if "translation" not in language:
                continue
            reference = language["translation"]
            data = generated[reference["filename"]]
            (mock / f"{reference['sha256']}.yaml").write_bytes(data)
            translation["entries"].append({"code": language["code"], "name": language["name"],
                                            "bytes": len(data), "sha256": reference["sha256"]})
        for kind, catalog in (("hyphenation", hyphenation), ("translation", translation)):
            filename = "hyphenation-v2.json" if kind == "hyphenation" else f"{kind}.json"
            (mock / filename).write_text(json.dumps(catalog, ensure_ascii=False, separators=(",", ":")))
        revision = common["revision"]
        prefix = f"snapshots/{revision}/"
        notice = b"TEST-ONLY functional fixture; not a distributable source/license arrangement.\n"
        path = prefix + "source/TEST-ONLY.txt"
        target = mock / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(notice)
        ref = {"path": path, "bytes": len(notice), "sha256": hashlib.sha256(notice).hexdigest()}
        index = {kind: {entry["code"]: {"files": [ref]} for entry in catalog["entries"]}
                 for kind, catalog in (("hyphenation", hyphenation), ("translation", translation))}
        for name in ("notices.json", "sources.json"):
            (mock / prefix / name).write_text(json.dumps(index, separators=(",", ":")))
        for kind, catalog in (("hyphenation", hyphenation), ("translation", translation)):
            extension = "cphyph" if kind == "hyphenation" else "yaml"
            for entry in catalog["entries"]:
                payload = mock / f"{entry['sha256']}.{extension}"
                destination = mock / prefix / kind / payload.name
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.move(payload, destination)
                expected = temp_root / "asset-expected" / f"{kind}-{entry['code']}.txt"
                expected.parent.mkdir(exist_ok=True)
                expected.write_text("source/TEST-ONLY.txt\nnotices.json\nsources.json\n")
        print("Asset smoke uses disposable working-source fixtures, not a release snapshot", flush=True)
    translation_file = mock / "translation.json"
    if translation_file.is_file():
        from generate_language_template import generate
        from publish_language_assets import catalog_key
        contract = json.loads(generate("simulator-local-fixture")["language-template.json"])
        # Obsolete-snapshot tests intentionally serve mismatched bytes at the
        # running firmware's lookup path, so parser rejection is still exercised.
        lookup = dict(json.loads(translation_file.read_bytes()),
                      source=contract["englishSourceSha256"], keyset=contract["keysetSha256"])
        destination = mock / catalog_key(lookup)
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(translation_file, destination)
    return mock


def run_smoke(args: argparse.Namespace) -> int:
    book = Path(args.book).resolve()
    if not book.exists():
        print(f"Smoke test book not found: {book}", file=sys.stderr)
        return 2

    key_change_book = Path(args.publisher_font_key_change_book).resolve() if args.publisher_font_key_change_book else None
    if key_change_book:
        if not args.publisher_fonts:
            print("--publisher-font-key-change-book requires --publisher-fonts", file=sys.stderr)
            return 2
        if not key_change_book.is_file():
            print(f"Publisher font key-change fixture not found: {key_change_book}", file=sys.stderr)
            return 2
        with zipfile.ZipFile(book) as original, zipfile.ZipFile(key_change_book) as changed:
            original_info = original.getinfo("OEBPS/body.ttf")
            changed_info = changed.getinfo("OEBPS/body.ttf")
            if (original_info.CRC, original_info.compress_size, original_info.file_size) != (
                    changed_info.CRC, changed_info.compress_size, changed_info.file_size):
                print("Adobe key-change fixtures must keep the body font ZIP member identical", file=sys.stderr)
                return 2
            if original.read("OEBPS/body.ttf") != changed.read("OEBPS/body.ttf"):
                print("Adobe key-change fixtures contain different body font bytes", file=sys.stderr)
                return 2
            if original.read("OEBPS/content.opf") == changed.read("OEBPS/content.opf"):
                print("Adobe key-change fixtures must have different package identifiers", file=sys.stderr)
                return 2

    recovery_initial = (Path(args.publisher_font_recovery_initial_book).resolve()
                        if args.publisher_font_recovery_initial_book else None)
    recovery_book = Path(args.publisher_font_recovery_book).resolve() if args.publisher_font_recovery_book else None
    if bool(recovery_initial) != bool(recovery_book):
        print("Publisher font recovery requires both initial and repaired EPUBs", file=sys.stderr)
        return 2
    if recovery_initial:
        if not args.publisher_fonts:
            print("Publisher font recovery requires --publisher-fonts", file=sys.stderr)
            return 2
        if not recovery_initial.is_file() or not recovery_book.is_file():
            print("Publisher font recovery fixture not found", file=sys.stderr)
            return 2
        with zipfile.ZipFile(recovery_initial) as initial, zipfile.ZipFile(recovery_book) as repaired:
            if (initial.read("OEBPS/content.opf") != repaired.read("OEBPS/content.opf") or
                    initial.read("OEBPS/style.css") != repaired.read("OEBPS/style.css") or
                    initial.read("OEBPS/body-bold.ttf") != repaired.read("OEBPS/body-bold.ttf") or
                    initial.read("OEBPS/body.ttf") == repaired.read("OEBPS/body.ttf")):
                print("Publisher recovery fixtures must only repair the regular body font", file=sys.stderr)
                return 2

    if args.build:
        build_simulator(args.env)

    program = program_path(args.env)
    if not program.exists():
        print(f"Simulator binary not found: {program}", file=sys.stderr)
        print(f"Run: pio run -e {args.env}", file=sys.stderr)
        return 2

    with tempfile.TemporaryDirectory(prefix="crossink-sim-smoke-") as temp_dir_name:
        temp_root = Path(temp_dir_name)
        repaired_css_retry_book = None
        if args.css_scope:
            simulator_book = prepare_css_scope_fixture(temp_root)
        elif args.css_toggle:
            simulator_book, repaired_css_retry_book, css_retry_member = prepare_css_retry_fixtures(temp_root, book)
        elif args.relayout_window and book == DEFAULT_BOOK:
            simulator_book = temp_root / "relayout-window.epub"
            prose = ("It was a clear morning when the first train pulled out of the station. "
                     "We watched the quiet mountains rise behind the hills on our journey. "
                     "The sun moved slowly across the water and the boats left for home. ")
            with zipfile.ZipFile(book) as source, zipfile.ZipFile(simulator_book, "w") as destination:
                for entry in source.infolist():
                    data = source.read(entry)
                    if args.relayout_publisher and entry.filename == "OEBPS/content.opf":
                        data = data.replace(b"</manifest>", b'<item id="test-relayout-css" href="relayout.css" media-type="text/css"/>'
                                            b'<item id="test-relayout-font" href="relayout.ttf" media-type="font/ttf"/></manifest>')
                    if entry.filename == "OEBPS/chapter1.xhtml":
                        body = "".join(f"<p>Passage {n}. {prose}</p>" for n in range(1600))
                        if args.relayout_styled:
                            css = ("body.test .content p.prose { margin: 0 0 .2em; text-indent: 1em; }"
                                   "body.test .content p.prose .accent { font-weight: bold; }")
                            if args.relayout_publisher:
                                css += ('@font-face { font-family: PreviewFixture; src: url(relayout.ttf); }'
                                        'body.test .content p.prose .accent { font-family: PreviewFixture; }')
                            body = "".join(f'<p class="prose"><span class="accent">Passage</span> {n}. '
                                           f'<em>{prose}</em></p>' for n in range(1600))
                            intro = ('<table><tr><td>Intro</td></tr></table>' if args.relayout_styled == "fallback"
                                     else ('<h1 class="title"><span role="doc-pagebreak" title="1" />A chapter</h1>'
                                           '<hr class="scene" />'))
                            body = body.replace('</p>', '<span role="doc-pagebreak" title="2" /></p>', 1)
                            parts = body.split('</p>')
                            body = ''.join(part + '</p>' + ('<hr class="scene" /><div class="ornament">—</div>' if n % 20 == 19 else '')
                                           for n, part in enumerate(parts[:-1]))
                            data = ('<html xmlns="http://www.w3.org/1999/xhtml"><head><title>Relayout</title>'
                                    '<link rel="stylesheet" href="relayout.css" /></head>'
                                    '<body class="test"><div class="content">' + intro + body
                                    + '</div></body></html>').encode()
                        else:
                            data = ('<html xmlns="http://www.w3.org/1999/xhtml"><head><title>Relayout</title></head>'
                                    + '<body>' + body + '</body></html>').encode()
                    destination.writestr(entry, data)
                if args.relayout_styled:
                    if not args.relayout_publisher:
                        # The preview asserts bold text supplied only by the nested import.
                        destination.writestr("OEBPS/relayout.css", '@import url("styles/base.css");')
                        destination.writestr("OEBPS/styles/base.css", '@import "../accent.css";')
                        destination.writestr("OEBPS/accent.css", '@import "relayout.css";' + css)
                    else:
                        destination.writestr("OEBPS/relayout.css", css)
                        destination.write(ROOT / "lib/EpdFont/builtinFonts/source/Bitter/Bitter-Regular.ttf",
                                          "OEBPS/relayout.ttf")
        elif args.clipping_selection and book == DEFAULT_BOOK:
            # Keep the original lookup words and add enough same-spine text
            # to exercise extension beyond two screens.
            simulator_book = temp_root / book.name
            paragraph = (
                b"<p>We followed the path down the hill and read a few lines from the "
                b"note before the last light faded over the water.</p>"
            )
            with zipfile.ZipFile(book) as source, zipfile.ZipFile(simulator_book, "w") as destination:
                for entry in source.infolist():
                    data = source.read(entry)
                    if entry.filename == "OEBPS/chapter1.xhtml":
                        data = data.replace(b"</body>", paragraph * 26 + b"</body>")
                    destination.writestr(entry, data)
        elif args.reading_speed and book == DEFAULT_BOOK:
            # The rendering matrix starts with short pages. Give the timer a
            # continuous run of prose for warm-up, interruption and reopen.
            simulator_book = temp_root / "reading-speed.epub"
            paragraph = (b"<p>It was a fine clear morning. The first train pulled out of the station and we set off "
                         b"on a journey to the far end of the valley. We watched the mountains rise behind the hills "
                         b"and saw little boats on the lake.</p>")
            with zipfile.ZipFile(book) as source, zipfile.ZipFile(simulator_book, "w") as destination:
                for entry in source.infolist():
                    data = source.read(entry)
                    if entry.filename == "OEBPS/chapter1.xhtml":
                        data = (b'<html xmlns="http://www.w3.org/1999/xhtml"><head><title>Reading</title></head>'
                                b'<body>' + paragraph * 100 + b'</body></html>')
                    destination.writestr(entry, data)
        else:
            simulator_book = book
        simulator_book_path = prepare_fs(temp_root, simulator_book)
        repaired_css_retry_book_path = (
            prepare_fs(temp_root, repaired_css_retry_book) if repaired_css_retry_book else None
        )

        if args.custom_sleep_images:
            # Small square with black/white halves: Fit needs centered margins,
            # Crop must fill the viewport, and both must scale the source up.
            size = 80
            pixels = b"".join(bytes([0 if x < size // 2 else 255]) * 3 for x in range(size)) * size
            header = struct.pack("<2sIHHIIIIHHIIIIII", b"BM", 54 + len(pixels), 0, 0, 54, 40,
                                 size, size, 1, 24, 0, len(pixels), 0, 0, 0, 0)
            (temp_root / "fs_" / "sleep-gray.bmp").write_bytes(header + bytes([128]) * len(pixels))
            (temp_root / "fs_" / "sleep-test.bmp").write_bytes(header + pixels)
            (temp_root / "fs_" / "sleep-replacement.bmp").write_bytes(header + bytes(255 - b for b in pixels))
        if args.font_dir:
            shutil.copytree(Path(args.font_dir), temp_root / "fs_" / "fonts", dirs_exist_ok=True)
        env = os.environ.copy()
        if args.css_scope:
            env["CROSSINK_SIMULATOR_SMOKE_CSS_SCOPE"] = "1"
        if args.publisher_fonts:
            env["CROSSINK_SIMULATOR_SMOKE_PUBLISHER_FONTS"] = "1"
        if args.css_toggle:
            env["CROSSINK_SIMULATOR_SMOKE_CSS_TOGGLE"] = "1"
            env["CROSSINK_SIMULATOR_SMOKE_CSS_RETRY_REPAIRED_BOOK"] = repaired_css_retry_book_path
        if key_change_book:
            env["CROSSINK_SIMULATOR_SMOKE_ADOBE_KEY_CHANGE_BOOK"] = str(key_change_book)
        if recovery_initial:
            env["CROSSINK_SIMULATOR_SMOKE_PUBLISHER_RECOVERY_INITIAL_BOOK"] = str(recovery_initial)
            env["CROSSINK_SIMULATOR_SMOKE_PUBLISHER_RECOVERY_BOOK"] = str(recovery_book)
        if args.ruled_lines:
            env["CROSSINK_SIMULATOR_SMOKE_RULED_LINES"] = "1"
        if args.text_darkness:
            env["CROSSINK_SIMULATOR_SMOKE_TEXT_DARKNESS"] = "1"
        if args.touch_availability:
            env["CROSSINK_SIMULATOR_SMOKE_TOUCH_AVAILABILITY"] = "1"
        if args.sleep_screen_colors:
            env["CROSSINK_SIMULATOR_SMOKE_SLEEP_SCREEN_COLORS"] = "1"
        if args.sleep_screen_captures:
            env["CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_CAPTURES"] = str(Path(args.sleep_screen_captures).resolve())
        if args.custom_sleep_images:
            env["CROSSINK_SIMULATOR_SMOKE_CUSTOM_SLEEP_IMAGES"] = "1"
            if args.about_captures:
                env["CROSSINK_UPSTREAM_FEATURE_CAPTURES"] = str(Path(args.about_captures).resolve())
        if args.font_browser_return:
            env["CROSSINK_SIMULATOR_SMOKE_FONT_BROWSER_RETURN"] = "1"
            env["CROSSPOINT_SIM_SILENT_REBOOT_MAGIC"] = str(0xC1EAB007)
            env["CROSSPOINT_SIM_SILENT_REBOOT_TARGET"] = "7"  # Manage Fonts minimal boot
            env["CROSSPOINT_SIM_SILENT_REBOOT_PAYLOAD"] = "0"
            settings = temp_root / "fs_" / ".crosspoint" / "crossink-settings.json"
            settings.parent.mkdir(parents=True, exist_ok=True)
            settings.write_text(json.dumps({"sdFontFamilyName": args.font_family, "fontSize": 12}))
        if args.dictionary_hints:
            env["CROSSINK_SIMULATOR_SMOKE_DICTIONARY_HINTS"] = "1"
        if args.unicode_spaces:
            env["CROSSINK_SIMULATOR_SMOKE_UNICODE_SPACES"] = "1"
        factory_flash = None
        if args.factory_flash:
            factory_flash = temp_root / "language-flash.bin"
            factory_flash.write_bytes(b"\xa5" * 0x14000)
            env["CROSSINK_LANGUAGE_FLASH"] = str(factory_flash)
        if args.asset_downloads:
            env["CROSSINK_SIMULATOR_SMOKE_ASSET_DOWNLOADS"] = "1"
            env["CROSSINK_ASSET_SMOKE_STAGE"] = "0"
            env.pop("CROSSINK_ASSET_SMOKE_HYPHENATION_ONLY", None)
            env.pop("CROSSINK_ASSET_SMOKE_EXPECT_TRANSLATION_REJECTION", None)
            env.pop("CROSSINK_ASSET_SMOKE_EMPTY_CATALOG", None)
            env.pop("CROSSINK_ASSET_SMOKE_SAVE_FAILURE", None)
            if args.asset_save_failure:
                env["CROSSINK_ASSET_SMOKE_SAVE_FAILURE"] = "1"
            if args.asset_expect_translation_rejection:
                env["CROSSINK_ASSET_SMOKE_EXPECT_TRANSLATION_REJECTION"] = "1"
            env["CROSSINK_SIM_HTTP_MOCK_ROOT"] = str(prepare_asset_mock(temp_root, args.asset_snapshot, args.asset_hyphenation_only))
            if args.asset_empty_catalog:
                catalog_path = Path(env["CROSSINK_SIM_HTTP_MOCK_ROOT"]) / "hyphenation-v2.json"
                catalog = json.loads(catalog_path.read_bytes())
                catalog["entries"] = []
                catalog_path.write_text(json.dumps(catalog, ensure_ascii=False, separators=(",", ":")))
                env["CROSSINK_ASSET_SMOKE_EMPTY_CATALOG"] = "1"
            env["CROSSPOINT_SIM_WIFI_NETWORKS"] = "asset-smoke:-40:open"
            env["CROSSINK_LANGUAGE_FLASH"] = str(temp_root / "language-flash.bin")
            if args.asset_hyphenation_only:
                env["CROSSINK_ASSET_SMOKE_HYPHENATION_ONLY"] = "1"
            if args.asset_captures:
                env["CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_CAPTURES"] = str(Path(args.asset_captures).resolve())
        if args.language_file:
            language_path = temp_root / "fs_" / ".crossink" / "languages" / "smoke.yaml"
            language_path.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(Path(args.language_file), language_path)
            env["CROSSINK_LANGUAGE_FLASH"] = str(temp_root / "language-flash.bin")
            installer_env = dict(env, CROSSINK_TEST_SD=str(temp_root / "fs_"))
            installed = subprocess.run(
                [str(Path(args.language_installer).resolve()), "install", "EN", "0",
                 "/.crossink/languages/smoke.yaml"],
                cwd=temp_root, env=installer_env, text=True, capture_output=True, check=True, timeout=30,
            )
            code, generation = installed.stdout.strip().split("|")
            settings = temp_root / "fs_" / ".crosspoint" / "crossink-settings.json"
            settings.parent.mkdir(parents=True, exist_ok=True)
            settings.write_text(
                json.dumps({"language": code, "languageCacheGeneration": int(generation)})
            )
        if args.hyphenation:
            from package_hyphenation import pack_bytes
            # Only the disposable fixture changes: exercise the reader's book
            # language independently of the selected interface language.
            target = temp_root / "fs_" / simulator_book_path.lstrip("/")
            updated = target.with_suffix(".hyphenation.epub")
            languages = 0
            with zipfile.ZipFile(target) as source, zipfile.ZipFile(updated, "w") as destination:
                for entry in source.infolist():
                    data = source.read(entry)
                    if entry.filename.endswith(".opf"):
                        data, found = re.subn(rb"(<dc:language[^>]*>).*?(</dc:language>)",
                                             rb"\g<1>de-DE\g<2>", data, flags=re.S)
                        languages += found
                    destination.writestr(entry, data)
            if not languages:
                raise ValueError("Hyphenation smoke fixture needs dc:language metadata")
            updated.replace(target)
            packs = temp_root / "fs_" / ".crossink" / "hyphenation"
            packs.mkdir(parents=True, exist_ok=True)
            data = pack_bytes("de")
            (packs / "hyph-de.cphyph").write_bytes(data)
            (packs / "hyph-fr.cphyph").write_bytes(data)  # mismatched header identity
            (packs / "hyph-zz.cphyph").write_bytes(data[:5] + b"zz" + data[7:])
            (packs / "hyph-zy.cphyph").write_bytes(data)  # mismatched community pack
            env["CROSSINK_SIMULATOR_SMOKE_HYPHENATION"] = "1"
            env["CROSSINK_HYPHENATION_SMOKE_UI"] = code if args.language_file else "EN"
        if args.hyphenation_captures:
            env["CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_CAPTURES"] = str(Path(args.hyphenation_captures).resolve())
        if args.filename_font_dir:
            shutil.copytree(Path(args.filename_font_dir), temp_root / "fs_" / ".crossink" / "languages" / "fonts", dirs_exist_ok=True)
        if args.filename_font_family:
            env["CROSSINK_SIMULATOR_SMOKE_FILENAME_FONT"] = args.filename_font_family
        if args.filename_font_error_family:
            env["CROSSINK_SIMULATOR_SMOKE_FILENAME_FONT_ERROR"] = args.filename_font_error_family
        if args.filename_font_captures:
            env["CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_CAPTURES"] = str(Path(args.filename_font_captures).resolve())
        if args.screen_calibration or args.theme_calibration:
            env["CROSSINK_SIMULATOR_SMOKE_CALIBRATION"] = "1"
            env["CROSSINK_CALIBRATION_PATH"] = str(temp_root / "device-calibration.nvs")
        if args.theme_calibration:
            # Add a real cover to the disposable book so this mode exercises
            # thumbnail generation as well as the injected pixel-pattern artwork.
            target = temp_root / "fs_" / simulator_book_path.lstrip("/")
            with zipfile.ZipFile(target) as archive:
                entries = [(info, archive.read(info)) for info in archive.infolist()]
            width, height = 300, 450
            raw = b"".join(b"\0" + bytes([y * 255 // (height - 1)]) * width for y in range(height))
            def png_chunk(kind: bytes, data: bytes) -> bytes:
                return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
            png = (b"\x89PNG\r\n\x1a\n" +
                   png_chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0)) +
                   png_chunk(b"IDAT", zlib.compress(raw)) + png_chunk(b"IEND", b""))
            with zipfile.ZipFile(target, "w") as archive:
                for info, data in entries:
                    if info.filename.endswith(".opf"):
                        text = data.decode("utf-8").replace("cover-image", "")
                        text = re.sub(r'<meta\b[^>]*name=[\'"]cover[\'"][^>]*/>', "", text)
                        text = text.replace("</metadata>", '<meta name="cover" content="dashboard-cover"/></metadata>')
                        text = text.replace("</manifest>", '<item id="dashboard-cover" href="dashboard-cover.png" '
                                            'media-type="image/png" properties="cover-image"/></manifest>')
                        data = text.encode("utf-8")
                        archive.writestr(str(Path(info.filename).parent / "dashboard-cover.png"), png)
                    archive.writestr(info, data)
            env["CROSSINK_SIMULATOR_SMOKE_THEME_CALIBRATION"] = "1"
        if args.status_bar_lifecycle:
            env["CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_LIFECYCLE"] = "1"
        if args.chapter_percentage:
            env["CROSSINK_SIMULATOR_SMOKE_CHAPTER_PERCENTAGE"] = "1"
        if args.double_press_shortcuts:
            env["CROSSINK_SIMULATOR_SMOKE_DOUBLE_PRESS"] = "1"
            env["CROSSPOINT_SIM_INPUT_SCRIPT"] = "5000:POWER:80;6000:POWER:80;8000:POWER:80;8420:POWER:80"
        if args.centered_status_bar:
            env["CROSSINK_SIMULATOR_SMOKE_CENTERED_STATUS_BAR"] = "1"
        if args.battery_icon:
            env["CROSSINK_SIMULATOR_SMOKE_BATTERY_ICON"] = "1"
        if args.status_bar_feature:
            env["CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_FEATURE"] = "1"
        if args.status_bar_captures:
            env["CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_CAPTURES"] = str(Path(args.status_bar_captures).resolve())
        if args.clipping_selection:
            env["CROSSINK_SIMULATOR_SMOKE_CLIPPING_SELECTION"] = "1"
            # Freeze page coverage so marker-geometry tests do not race an
            # incremental section updating the saved range's layout metadata.
            settings = temp_root / "fs_" / ".crosspoint" / "crossink-settings.json"
            settings.parent.mkdir(parents=True, exist_ok=True)
            values = json.loads(settings.read_text()) if settings.exists() else {}
            values["indexingMethod"] = 1
            settings.write_text(json.dumps(values))
        if args.dictionary or args.clipping_selection:
            dictionary = temp_root / "fs_" / "dictionary-smoke"
            dictionary.mkdir()
            words = sorted(["accord", "aime", "après", "d'accord", "est", "histoire", "inspecteur", "école"])
            index = bytearray()
            definitions = bytearray()
            for word in words:
                definition = f"Definition of {word}".encode()
                index.extend(word.encode() + b"\0" + struct.pack(">II", len(definitions), len(definition)))
                definitions.extend(definition)
            (dictionary / "dict.idx").write_bytes(index)
            if args.dictionary_dictzip:
                (dictionary / "dict.dict.dz").write_bytes(dictzip_bytes(definitions))
            else:
                (dictionary / "dict.dict").write_bytes(definitions)
            (dictionary / "dict.ifo").write_text(
                "StarDict's dict ifo file\nversion=2.4.2\nbookname=French smoke\n"
                f"wordcount={len(words)}\nidxfilesize={len(index)}\nsametypesequence=m\n"
            )
            if args.clipping_selection:
                # The selected dictionary has an alias for the same word that
                # the secondary dictionary defines directly. The direct match must win.
                (dictionary / "dict.syn").write_bytes(b"the\0" + struct.pack(">I", words.index("accord")))
                fallback = temp_root / "fs_" / "Fallback"
                fallback.mkdir()
                definition = b"Definition from the fallback dictionary."
                (fallback / "dict.dict").write_bytes(definition)
                (fallback / "dict.idx").write_bytes(b"the\0" + struct.pack(">II", 0, len(definition)))
                (fallback / "dict.syn").write_bytes(b"bottom\0" + struct.pack(">I", 0))
                (fallback / "dict.ifo").write_text("StarDict's dict ifo file\nsametypesequence=m\n")
            if args.dictionary and not args.clipping_selection:
                env["CROSSINK_SIMULATOR_SMOKE_DICTIONARY"] = "1"
        if args.dictionary_dictzip:
            env["CROSSINK_SIMULATOR_SMOKE_DICTZIP"] = "1"
            compressed_dictionary = temp_root / "fs_" / ".dictionaries" / "Dictzip"
            compressed_dictionary.mkdir(parents=True)
            definitions = b"Dictionary power button paging keeps this definition readable.\n" * 60
            (compressed_dictionary / "dict.dict.dz").write_bytes(dictzip_bytes(definitions))
            (compressed_dictionary / "dict.idx").write_bytes(b"Paging\0" + struct.pack(">II", 0, len(definitions)))
            (compressed_dictionary / "dict.ifo").write_text("StarDict's dict ifo file\nsametypesequence=m\n")
        if args.dictionary_paging:
            env["CROSSINK_SIMULATOR_SMOKE_DICTIONARY_PAGING"] = "1"
        if args.font_dir and args.font_family:
            env["CROSSINK_SIMULATOR_SMOKE_ISOLATED_FONTS"] = "1"
        if args.font_family:
            env["CROSSINK_SIMULATOR_SMOKE_FONT_FAMILY"] = args.font_family
        if args.reader_font_layout:
            env["CROSSINK_SIMULATOR_SMOKE_READER_FONT_LAYOUT"] = "1"
        if args.font_cache_identity:
            env["CROSSINK_SIMULATOR_SMOKE_FONT_CACHE_IDENTITY"] = "1"
        if args.c3_font_sizes:
            env["CROSSINK_SIMULATOR_SMOKE_C3_FONT_SIZES"] = "1"
        if args.cpfont_heading_sizes:
            env["CROSSINK_SIMULATOR_SMOKE_CPFONT_HEADINGS"] = "1"
        if args.font_size_book:
            env["CROSSINK_SIMULATOR_SMOKE_FONT_SIZE_BOOK"] = "1"
            env["CROSSINK_SIMULATOR_SMOKE_FONT_SIZE_INITIAL"] = args.font_size_initial
        if args.gesture_shortcuts:
            env["CROSSINK_SIMULATOR_SMOKE_GESTURE_SHORTCUTS"] = "1"
        if args.font_recovery:
            env["CROSSINK_SIMULATOR_SMOKE_FONT_RECOVERY"] = "1"
        env["CROSSINK_SIMULATOR_SMOKE_TEST"] = "1"
        if args.recent_books:
            env["CROSSINK_SIMULATOR_SMOKE_RECENTS"] = "truncated" if args.truncate_recents else "full"
            root = temp_root / "fs_"
            (root / ".crosspoint").mkdir(exist_ok=True)
            with (root / ".crosspoint" / "recent.bin").open("wb") as recent:
                recent.write(bytes((args.recent_books, 24)))
                for index in range(24):
                    # Exercise both discovered and stored metadata in v2.
                    name = f"legacy-{index}." + ("dat" if args.recent_books == 2 and index % 2 else "txt")
                    (root / name).touch()
                    fields = ["/" + name]
                    if args.recent_books >= 2:
                        fields.extend([name, "Author"])
                    if args.recent_books == 3:
                        fields.append("")
                    for field in fields:
                        recent.write(struct.pack("<I", len(field)) + field.encode())
                    if args.truncate_recents and index == 2:
                        recent.truncate(recent.tell() - 1)
                        break
        if args.charge_preparation or args.charge_preparation_small_stack:
            env["CROSSINK_SIMULATOR_SMOKE_CHARGE_PREPARATION"] = "1"
        if args.charge_preparation_small_stack:
            env["CROSSINK_SIMULATOR_SMOKE_CHARGE_PREPARATION_SMALL_STACK"] = "1"
        if args.charge_preparation:
            charging_folder = temp_root / "fs_" / "charging-partial"
            charging_folder.mkdir()
            shutil.copy2(ROOT / "test" / "epubs" / "font-prewarm-benchmark.epub", charging_folder / "book.epub")
            with zipfile.ZipFile(temp_root / "fs_" / "charging-image.epub", "w") as archive:
                archive.writestr("mimetype", "application/epub+zip")
                archive.writestr("META-INF/container.xml",
                                 '<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container" version="1.0">'
                                 '<rootfiles><rootfile full-path="book.opf" media-type="application/oebps-package+xml"/>'
                                 '</rootfiles></container>')
                archive.writestr("book.opf",
                                 '<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="id">'
                                 '<metadata xmlns:dc="http://purl.org/dc/elements/1.1/">'
                                 '<dc:identifier id="id">charging-image</dc:identifier><dc:title>Charging Image</dc:title>'
                                 '<dc:language>en</dc:language></metadata>'
                                 '<manifest><item id="chapter" href="chapter.xhtml" media-type="application/xhtml+xml"/>'
                                 '<item id="image" href="pixel.gif" media-type="image/gif"/></manifest>'
                                 '<spine><itemref idref="chapter"/></spine></package>')
                archive.writestr("chapter.xhtml",
                                 '<html xmlns="http://www.w3.org/1999/xhtml"><head><title>Image</title></head>'
                                 '<body><p>Before</p><img src="pixel.gif" alt="Unavailable image"/><p>After</p></body></html>')
                archive.writestr("pixel.gif", bytes.fromhex(
                    "47494638396101000100800000000000ffffff21f90401000000002c000000000100010000020144003b"))
            with zipfile.ZipFile(temp_root / "fs_" / "charging-image.epub") as src, \
                    zipfile.ZipFile(temp_root / "fs_" / "replacement.epub", "w") as dst:
                for member in src.infolist():
                    data = src.read(member)
                    if member.filename == "chapter.xhtml":
                        data = data.replace(b"Before", b"Second")
                    dst.writestr(member, data)
        if args.sd_debug_log:
            env["CROSSINK_SIMULATOR_SMOKE_SD_DEBUG_LOG"] = "1"
        if args.wifi_transmit_power:
            env["CROSSINK_SIMULATOR_SMOKE_WIFI_POWER"] = "1"
        if args.image_display:
            env["CROSSINK_SIMULATOR_SMOKE_IMAGE_DISPLAY"] = "1"
        if args.indexing_policy:
            env["CROSSINK_SIMULATOR_SMOKE_INDEXING_POLICY"] = "1"
        if args.tilt_settings:
            env["CROSSINK_SIMULATOR_SMOKE_TILT_SETTINGS"] = "1"
        if args.receive_folder:
            env["CROSSINK_SIMULATOR_SMOKE_RECEIVE_FOLDER"] = "1"
        if args.receive_folder_captures:
            env["CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_CAPTURES"] = str(Path(args.receive_folder_captures).resolve())
        env["CROSSINK_SIMULATOR_SMOKE_BOOK"] = simulator_book_path
        if args.reading_speed:
            env["CROSSINK_SIMULATOR_SMOKE_READING_SPEED"] = "1"
        if args.relayout_window:
            env["CROSSINK_SIMULATOR_SMOKE_RELAYOUT_WINDOW"] = "1"
            if args.relayout_edge_swipe:
                env["CROSSINK_SIMULATOR_RELAYOUT_EDGE_SWIPE"] = "1"
            if args.relayout_styled:
                env["CROSSINK_SIMULATOR_RELAYOUT_STYLED"] = args.relayout_styled
            if args.relayout_spine is not None:
                env["CROSSINK_SIMULATOR_RELAYOUT_SPINE"] = str(args.relayout_spine)
            if args.relayout_publisher:
                env["CROSSINK_SIMULATOR_RELAYOUT_PUBLISHER"] = args.relayout_publisher
        if args.next_chapter_prefetch:
            env["CROSSINK_SIMULATOR_SMOKE_NEXT_CHAPTER_PREFETCH"] = "1"
        env["CROSSINK_SIMULATOR_SMOKE_PAGE_TURNS"] = str(args.page_turns)
        if args.context_menu_sync_return:
            env["CROSSINK_SIMULATOR_SMOKE_CONTEXT_MENU_SYNC_RETURN"] = args.context_menu_sync_return
            env["CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_RETURN"] = "1"
        if args.file_browser_sync_return:
            env["CROSSINK_SIMULATOR_SMOKE_FILE_BROWSER_SYNC_RETURN"] = "1"
        if args.reader_top_drawer:
            env["CROSSINK_SIMULATOR_SMOKE_READER_TOP_DRAWER"] = "1"
        if args.frontlight_sync:
            env["CROSSINK_SIMULATOR_SMOKE_FRONTLIGHT_SYNC"] = "1"
        if args.frontlight_chapter_wrap:
            env["CROSSINK_SIMULATOR_SMOKE_FRONTLIGHT_CHAPTER_WRAP"] = "1"
        if args.frontlight_layout:
            env["CROSSINK_SIMULATOR_SMOKE_FRONTLIGHT_LAYOUT"] = "1"
        if args.frontlight_captures:
            capture_dir = Path(args.frontlight_captures).resolve()
            capture_dir.mkdir(parents=True, exist_ok=True)
            env["CROSSINK_SIMULATOR_SMOKE_FRONTLIGHT_CAPTURES"] = str(capture_dir)
        if args.opds_catalog:
            env["CROSSINK_SIMULATOR_SMOKE_OPDS_CATALOG"] = "1"
        if args.support_export:
            env["CROSSINK_SIMULATOR_SMOKE_SUPPORT_EXPORT"] = "1"
        if args.bookmarks:
            env["CROSSINK_SIMULATOR_SMOKE_BOOKMARKS"] = "1"
        if args.clipping_metadata:
            env["CROSSINK_SIMULATOR_SMOKE_CLIPPING_METADATA"] = "1"
        if args.about:
            env["CROSSINK_SIMULATOR_SMOKE_ABOUT"] = "1"
        if args.release_notes:
            env["CROSSINK_SIMULATOR_SMOKE_RELEASE_NOTES"] = "1"
        if args.about_captures:
            env["CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_CAPTURES"] = str(Path(args.about_captures).resolve())
        if args.sync_server_captures:
            env["CROSSINK_SIMULATOR_SMOKE_STATUS_BAR_CAPTURES"] = str(Path(args.sync_server_captures).resolve())
            env["CROSSINK_SIMULATOR_SMOKE_SYNC_SERVER_CAPTURES"] = "1"
        if args.settings_tab_swipes:
            env["CROSSINK_SIMULATOR_SMOKE_SETTINGS_TAB_SWIPES"] = "1"
        if args.settings_back:
            env["CROSSINK_SIMULATOR_SMOKE_SETTINGS_BACK"] = "1"
        if args.interval_layout:
            env["CROSSINK_SIMULATOR_SMOKE_INTERVAL_LAYOUT"] = "1"
        if args.settings_tabs:
            env["CROSSINK_SIMULATOR_SMOKE_SETTINGS_TABS"] = "1"
        if args.page_turn_directions:
            env["CROSSINK_SIMULATOR_SMOKE_PAGE_TURN_DIRECTIONS"] = "1"
        if args.menu_orientation:
            env["CROSSINK_SIMULATOR_SMOKE_MENU_ORIENTATION"] = "1"
        if args.home_swipe:
            env["CROSSINK_SIMULATOR_SMOKE_HOME_SWIPE"] = "1"
        if args.home_cover_menus:
            env["CROSSINK_SIMULATOR_SMOKE_HOME_COVER_MENUS"] = "1"
        if args.home_themes:
            env["CROSSINK_SIMULATOR_SMOKE_HOME_THEMES"] = "1"
        if args.theme:
            env["CROSSINK_SIMULATOR_SMOKE_THEME"] = str(THEMES[args.theme])
        if args.headless:
            env.setdefault("SDL_VIDEODRIVER", "dummy")

        print(f"Running simulator smoke test with isolated fs_: {temp_root / 'fs_'}", flush=True)
        proc = subprocess.run(
            [str(program)],
            cwd=temp_root,
            env=env,
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=args.timeout if args.timeout is not None else (300 if args.asset_downloads or args.frontlight_layout else 180 if args.about or args.support_export or args.filename_font_family else 120),
        )

        if factory_flash and factory_flash.read_bytes() != b"\xa5" * 0x14000:
            raise AssertionError("Factory partition was modified")

    print(proc.stdout, end="")

    if proc.returncode != 0:
        print(f"Simulator smoke test failed with exit code {proc.returncode}", file=sys.stderr)
        return proc.returncode

    if args.charge_preparation_small_stack and "Simulator smoke test passed: charging skips the small render stack" not in proc.stdout:
        print("Simulator did not exercise charging sleep on the small render stack", file=sys.stderr)
        return 2
    if args.charge_preparation and (
        "Simulator smoke test passed: charging preparation" not in proc.stdout
        or "Reused prepared layout for " not in proc.stdout
    ):
        print("Simulator did not complete charging preparation and reuse checks", file=sys.stderr)
        return 2

    if args.publisher_fonts and "Simulator smoke test passed: publisher fonts" not in proc.stdout:
        print("Simulator did not complete publisher-font checks", file=sys.stderr)
        return 2

    if args.css_scope and "Simulator smoke test passed: stylesheet scope" not in proc.stdout:
        print("Simulator did not complete stylesheet scope checks", file=sys.stderr)
        return 2
    if args.css_toggle and "Simulator smoke test passed: CSS toggle" not in proc.stdout:
        print("Simulator did not complete CSS-toggle checks", file=sys.stderr)
        return 2
    if args.css_toggle and f"Could not read CSS file: {css_retry_member}" not in proc.stdout:
        print("Simulator did not exercise the injected stylesheet read failure", file=sys.stderr)
        return 2
    if args.css_toggle and "CSS completion retry stopped; keeping the existing partial rules cache" not in proc.stdout:
        print("Simulator did not exercise a failed warm CSS completion retry", file=sys.stderr)
        return 2
    if args.css_toggle and "Partial CSS retry preserved cache/layout bytes" not in proc.stdout:
        print("Simulator did not verify CSS cache/layout preservation and completion", file=sys.stderr)
        return 2

    if args.language_file and f"Mapped {code} " not in proc.stdout:
        print(f"Simulator did not boot with cached language {code}", file=sys.stderr)
        return 2

    for pattern in CRASH_PATTERNS:
        if pattern in proc.stdout:
            print(f"Simulator smoke test output contained crash pattern: {pattern}", file=sys.stderr)
            return 2

    if "Simulator smoke test passed" not in proc.stdout:
        print("Simulator smoke test did not print its success marker", file=sys.stderr)
        return 2

    if args.recent_books and "Simulator smoke test passed: recent books" not in proc.stdout:
        print("Simulator did not complete Recents checks", file=sys.stderr)
        return 2

    if args.reading_speed and "Simulator smoke test passed: cumulative EPUB reading speed after sleep" not in proc.stdout:
        print("Simulator did not complete reading speed checks", file=sys.stderr)
        return 2

    if args.relayout_window and "Simulator smoke test passed: EPUB relayout window" not in proc.stdout:
        return 1
    if args.next_chapter_prefetch and "Simulator smoke test passed: next chapter prefetch" not in proc.stdout:
        print("Simulator did not complete next chapter prefetch checks", file=sys.stderr)
        return 2

    if args.text_darkness and "Simulator smoke test passed: text darkness" not in proc.stdout:
        print("Simulator did not complete text darkness checks", file=sys.stderr)
        return 2

    if args.bookmarks and "Simulator smoke test passed: bookmarks" not in proc.stdout:
        print("Simulator did not complete bookmark checks", file=sys.stderr)
        return 2

    if args.sd_debug_log and "Simulator smoke test passed: SD debug log" not in proc.stdout:
        print("Simulator did not complete SD debug log checks", file=sys.stderr)
        return 2

    if args.wifi_transmit_power and "Simulator smoke test passed: Wi-Fi transmit power" not in proc.stdout:
        print("Simulator did not complete Wi-Fi transmit-power checks", file=sys.stderr)
        return 2

    if args.frontlight_chapter_wrap and "Simulator smoke test passed: frontlight chapter wrap" not in proc.stdout:
        raise AssertionError("Frontlight chapter wrap test did not pass")
    if args.settings_tab_swipes and "Simulator smoke test passed: settings tab swipes" not in proc.stdout:
        raise AssertionError("Settings tab swipe test did not pass")
    if args.settings_back and "Simulator smoke test passed: settings back zones" not in proc.stdout:
        print("Simulator did not complete the Settings back-zone checks", file=sys.stderr)
        return 2

    if args.interval_layout and "Simulator smoke test passed: interval layout" not in proc.stdout:
        print("Simulator did not complete the interval layout checks", file=sys.stderr)
        return 2

    if args.menu_orientation and "Simulator smoke test passed: menu orientation" not in proc.stdout:
        print("Simulator did not complete the menu orientation checks", file=sys.stderr)
        return 2

    if args.release_notes and "Simulator smoke test passed: release notes" not in proc.stdout:
        print("Simulator did not complete the release notes checks", file=sys.stderr)
        return 2

    if args.clipping_metadata and "Simulator smoke test passed: clipping metadata" not in proc.stdout:
        print("Simulator did not complete clipping metadata checks", file=sys.stderr)
        return 2

    if args.clipping_selection and "Simulator smoke test passed: touch clipping actions" not in proc.stdout:
        print("Simulator did not complete the touch clipping checks", file=sys.stderr)
        return 2

    asset_marker = ("Simulator smoke test passed: empty catalog" if args.asset_empty_catalog else
                    "Simulator smoke test passed: language save failure" if args.asset_save_failure else
                    "Simulator smoke test passed: asset downloads")
    if args.asset_downloads and asset_marker not in proc.stdout:
        print("Simulator did not complete asset download integration checks", file=sys.stderr)
        return 2

    if args.asset_expect_translation_rejection and "obsolete translation catalog rejected" not in proc.stdout:
        print("Simulator did not reject the obsolete translation contract", file=sys.stderr)
        return 2

    if args.font_recovery and "Simulator smoke test passed: font recovery" not in proc.stdout:
        print("Simulator did not complete the font recovery checks", file=sys.stderr)
        return 2

    if args.c3_font_sizes and "Simulator smoke test passed: bitmap font sizes" not in proc.stdout:
        print("Simulator did not complete the bitmap font-size checks", file=sys.stderr)
        return 2

    if args.cpfont_heading_sizes and "Publisher cpfont headings: sizes, layout, reload, dictionary and resize passed" not in proc.stdout:
        print("Simulator did not complete the publisher cpfont heading checks", file=sys.stderr)
        return 2

    if args.reader_font_layout and "Simulator smoke test passed: reader font layout" not in proc.stdout:
        print("Simulator did not complete the Reader Font layout checks", file=sys.stderr)
        return 2

    if args.font_browser_return and "Simulator smoke test passed: font browser return" not in proc.stdout:
        print("Simulator did not complete the font browser return checks", file=sys.stderr)
        return 2

    if args.font_cache_identity and "Simulator smoke test passed: font cache identity" not in proc.stdout:
        print("Simulator did not complete font cache identity checks", file=sys.stderr)
        return 2

    if args.font_family and not args.c3_font_sizes and not args.reader_font_layout and not args.font_browser_return and not args.font_cache_identity:
        tab_change = proc.stdout.find("Reader Menu tab changed after TTF Native selection")
        reader_return = proc.stdout.find("Reader restored after TTF Native selection", tab_change)
        if tab_change < 0 or reader_return < 0 or "Loading file:" not in proc.stdout[tab_change:reader_return]:
            print("Reader did not reload its page after changing TTF options and switching tabs", file=sys.stderr)
            return 2

    return 0


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--touch-availability", action="store_true", help="Check Home redraws after delayed touch startup and hardware loss")
    parser.add_argument("--sleep-screen-colors", action="store_true", help="Check retained sleep screen colors, Dark Mode preference and default fallback")
    parser.add_argument("--sleep-screen-captures", help="Directory for Page Overlay display-color captures (PGM)")
    parser.add_argument("--custom-sleep-images", action="store_true", help="Check custom BMP Fit/Crop, orientation and cached redraws; captures via --about-captures")
    parser.add_argument("--dictionary-hints", action="store_true", help="Check dictionary hints preserve surrounding book pixels and clear old labels")
    parser.add_argument("--unicode-spaces", action="store_true", help="Check native Unicode spacing metrics and blank normal, rotated and scaled rendering")
    parser.add_argument("--factory-flash", action="store_true",
                        help="Use the reported 80 KiB factory partition; verify it remains unchanged (S3 profiles)")
    parser.add_argument("--book", default=str(DEFAULT_BOOK), help="EPUB fixture to copy into the isolated simulator fs_")
    parser.add_argument("--reading-speed", action="store_true", help="Check EPUB session and book WPM across menu pauses, reopening and sleep")
    parser.add_argument("--relayout-window", action="store_true", help="Check provisional EPUB page turns and exact-layout handoff")
    parser.add_argument("--relayout-edge-swipe", action="store_true",
                        help="Exercise forward and left-edge previous-page swipes in a landscape CW EPUB reflow window")
    parser.add_argument("--relayout-styled", choices=("preview", "baseline", "fallback"),
                        help="Use a linked stylesheet with the relayout window smoke test")
    parser.add_argument("--relayout-spine", type=int,
                        help="Use a zero-based spine in the supplied EPUB for a styled landscape relayout")
    parser.add_argument("--relayout-publisher", choices=("warm", "cold"),
                        help="Embed a real font in the styled relayout fixture and test font admission")
    parser.add_argument("--truncate-recents", action="store_true",
                        help="Interrupt the third --recent-books record to check partial reads")
    parser.add_argument("--recent-books", type=int, choices=(1, 2, 3),
                        help="Check oversized recent.bin migration and deferred finished-book removal")
    parser.add_argument("--next-chapter-prefetch", action="store_true",
                        help="Verify PSRAM chapter prefetch yields to input and reuses its saved pages on a turn")
    parser.add_argument("--publisher-fonts", action="store_true",
                        help="Run publisher-font cache, registration and extraction checks")
    parser.add_argument("--css-scope", action="store_true", help="Check EPUB stylesheet scoping and cascade order")
    parser.add_argument("--css-toggle", action="store_true",
                        help="Build CSS and full/incremental sections, then verify partial-cache retry preservation")
    parser.add_argument("--publisher-font-key-change-book",
                        help="Second Adobe-obfuscated EPUB with the same font member and a changed UUID")
    parser.add_argument("--publisher-font-recovery-initial-book",
                        help="Bold-only EPUB whose regular body face initially fails to load")
    parser.add_argument("--publisher-font-recovery-book",
                        help="Same EPUB after repairing the regular body face")
    parser.add_argument("--env", choices=("simulator", "simulator-X3", "x4-classic-simulator", "sticky-simulator", "x4-pro-simulator", "metalio-eink4-plus-simulator"), default="simulator",
                        help="PlatformIO simulator environment to build and run")
    parser.add_argument("--status-bar-lifecycle", action="store_true", help="Exercise reader settings return and reflow")
    charging = parser.add_mutually_exclusive_group()
    charging.add_argument("--charge-preparation", action="store_true",
                          help="Check the System picker and charging sleep EPUB caches")
    charging.add_argument("--charge-preparation-small-stack", action="store_true",
                          help="Check charging sleep with the C3 network render stack budget")
    parser.add_argument("--sd-debug-log", action="store_true", help="Check bounded SD-only debug log recording")
    parser.add_argument("--wifi-transmit-power", action="store_true", help="Check Wi-Fi power defaults, device picker and persistence")
    parser.add_argument("--image-display", action="store_true", help="Check combined image choices and saved preference compatibility")
    parser.add_argument("--indexing-policy", action="store_true", help="Check incremental indexing defaults, settings visibility and old per-book overrides")
    parser.add_argument("--tilt-settings", action="store_true", help="Check tilt preference visibility, device editing and persistence")
    parser.add_argument("--chapter-percentage", action="store_true", help="Check chapter percentage slot selection, removal, reload and rendered formats")
    parser.add_argument("--double-press-shortcuts", action="store_true", help="Check Power and Side double-press shortcut handling")
    parser.add_argument("--centered-status-bar", action="store_true", help="Check Center Status Bar and Separator rows, popups and persistence")
    parser.add_argument("--battery-icon", action="store_true", help="Check battery fill at standard and device-scaled sizes")
    parser.add_argument("--status-bar-feature", action="store_true", help="Check status bar visibility, independent sizes, disk reload and rendered theme/orientation matrix")
    parser.add_argument("--theme-calibration", action="store_true", help="Check Minimal/Dashboard home and sleep artwork against calibrated bounds")
    parser.add_argument("--screen-calibration", action="store_true", help="Check screen calibration button/touch editing, save, cancel, reset and rotations")
    parser.add_argument("--receive-folder", action="store_true", help="Check receive folder selection, navigation and cancellation")
    parser.add_argument("--receive-folder-captures", help="Directory for receive folder picker framebuffer captures (PGM)")
    parser.add_argument("--status-bar-captures", help="Directory for status bar feature framebuffer captures (PGM)")
    parser.add_argument("--language-file", help="SD language YAML installed before boot for localized smoke checks")
    parser.add_argument("--language-installer", help="Native I18nIntegrationTool built from the same source (required with --language-file)")
    parser.add_argument("--asset-downloads", action="store_true", help="Check mocked online catalog/download/explicit activation across minimal-boot reboots (requires test-only .invalid compiled endpoint)")
    parser.add_argument("--asset-snapshot", help="Producer snapshot directory or snapshot.json copied read-only into disposable HTTP fixtures")
    parser.add_argument("--asset-hyphenation-only", action="store_true", help="Run first-phase hyphenation without requiring a matching translation contract")
    parser.add_argument("--asset-expect-translation-rejection", action="store_true", help="Require supplied obsolete translation catalog to be rejected after hyphenation succeeds")
    parser.add_argument("--asset-empty-catalog", action="store_true", help="Verify a valid empty catalog exits without a transfer or network-error retry")
    parser.add_argument("--asset-save-failure", action="store_true", help="Force settings publication failure after language preparation and verify explicit recovery restart")
    parser.add_argument("--asset-captures", help="Directory for asset-download framebuffer captures (PGM)")
    parser.add_argument("--hyphenation", action="store_true", help="Check SD pack management, pinned flash banks, restart activation and deletion")
    parser.add_argument("--hyphenation-captures", help="Directory for hyphenation manager framebuffer captures (PGM)")
    parser.add_argument("--clipping-selection", action="store_true", help="Check floating text actions, selection handles, dismissal and saving")
    parser.add_argument("--dictionary", action="store_true", help="Check French contractions and exact dictionary matches")
    parser.add_argument("--dictionary-dictzip", action="store_true", help="Use dictzip fixtures with dictionary lookup/paging checks")
    parser.add_argument("--dictionary-paging", action="store_true", help="Check power-button dictionary page turns")
    parser.add_argument("--gesture-shortcuts", action="store_true", help="Check page gesture and front-button shortcut migrations, input, catalogs and UI")
    parser.add_argument("--c3-font-sizes", "--bitmap-font-sizes", dest="c3_font_sizes", action="store_true", help="Check bitmap font sizes, inline layout, page cache, selection and SD reload")
    parser.add_argument("--font-cache-identity", action="store_true", help="Check equivalent bitmap size hints preserve fonts and cached pages (requires a cpfont family with 14/17/21pt files)")
    parser.add_argument("--cpfont-heading-sizes", action="store_true", help="Check publisher heading targets with an 8-20pt cpfont family (requires --c3-font-sizes, --font-dir and --font-family)")
    parser.add_argument("--font-size-book", action="store_true", help="Also render every page of --book with C3 fonts, checking its opening drop cap")
    parser.add_argument("--font-size-initial", default="R", help="Expected drop-cap text in --font-size-book (default: R)")
    parser.add_argument("--font-dir", help="Font fixtures copied into isolated /fonts")
    parser.add_argument("--filename-font-dir", help="TTF family fixtures copied into /.crossink/languages/fonts")
    parser.add_argument("--filename-font-family", help="Check filename font picker, mixed glyphs and storage lifecycle (S3)")
    parser.add_argument("--filename-font-error-family", help="Family that must remain visible with a load error and preserve the previous choice")
    parser.add_argument("--filename-font-captures", help="Directory for filename font framebuffer captures (PGM)")
    parser.add_argument("--ruled-lines", action="store_true", help="Check line shades on the same EPUB or TXT page; captures via --about-captures")
    parser.add_argument("--text-darkness", action="store_true", help="Check text darkness persistence, reader menu and bitmap/TTF shading (S3); captures via --about-captures")
    parser.add_argument("--font-recovery", action="store_true", help="Check reader selection recovery after font catalog memory pressure")
    parser.add_argument("--font-browser-return", action="store_true", help="Check SD font lookup and book rendering after leaving a minimal-network font browser boot")
    parser.add_argument("--font-family", help="Exercise custom-font size and dictionary lifecycle")
    parser.add_argument("--reader-font-layout", action="store_true", help="Check Reader Font row bounds, scrolling and TTF touch navigation across orientations and UI sizes (X4 Pro; requires --font-dir and --font-family)")
    parser.add_argument("--timeout", type=int, help="Seconds before the simulator run is treated as hung (default: 120; 180 for about, support export or filename fonts; 300 for frontlight layout or asset downloads)")
    parser.add_argument("--page-turns", type=int, default=2, help="Number of EPUB page-forward taps to run")
    parser.add_argument("--theme", choices=sorted(THEMES), help="UI theme to use during the smoke test")
    parser.add_argument("--context-menu-sync-return", choices=["file-browser", "library", "home", "home-drawer", "reader-drawer"], help="Check book sync return across network reboots")
    parser.add_argument("--file-browser-sync-return", action="store_true", help="Check browser sync return across network reboots")
    parser.add_argument("--reader-top-drawer", action="store_true", help="Check capability-based reader top drawer, details/light controls, dismissal, bottom menu and Home action")
    parser.add_argument("--frontlight-sync", action="store_true", help="Check frontlight sync outside the reader with stats enabled and disabled (X4 Pro)")
    parser.add_argument("--frontlight-chapter-wrap", action="store_true", help="Check long chapter titles in Frontlight and reader-details drawers across themes, rotations and scales")
    parser.add_argument("--frontlight-layout", action="store_true", help="Check frontlight drawer bounds, handle swipes/taps, reader return and explicit Home across scales, orientations and themes (X4 Pro)")
    parser.add_argument("--frontlight-captures", help="Directory for frontlight layout framebuffer captures (PGM)")
    parser.add_argument("--opds-catalog", action="store_true", help="Check OPDS catalog release and download return flows")
    parser.add_argument("--support-export", action="store_true", help="Check support export privacy, scopes, cancellation and failure preservation")
    parser.add_argument("--bookmarks", action="store_true", help="Check long bookmark lists from Home and the reader, scrolling, deletion and jumps; captures via --about-captures")
    parser.add_argument("--clipping-metadata", action="store_true", help="Check finished-book metadata migration, blank saved-book recovery and filename fallback; captures via --about-captures")
    parser.add_argument("--about", action="store_true", help="Check About navigation, paging and read-only snapshots across scales/orientations")
    parser.add_argument("--release-notes", action="store_true", help="Check the one-time What's New screen (Download, Update, touch Later vs swipe, landscape hints) and the Settings Release Notes entry; captures via --about-captures")
    parser.add_argument("--about-captures", help="Directory for About framebuffer captures (PGM)")
    parser.add_argument("--sync-server-captures", help="Directory for Sync Server settings captures (PGM)")
    parser.add_argument("--settings-tab-swipes", action="store_true", help="Check touch category navigation, modal isolation, and existing gestures across layouts")
    parser.add_argument("--settings-back", action="store_true", help="Check consistent back headers, tap targets and navigation across screens, themes, orientations and sizes (touch profiles)")
    parser.add_argument("--interval-layout", action="store_true", help="Check interval picker spacing and touch targets in all rotations and UI scales; captures via --about-captures")
    parser.add_argument("--settings-tabs", action="store_true", help="Check Metalio Settings category text and actual touch targets")
    parser.add_argument("--page-turn-directions", action="store_true", help="Check physical page-turn directions in all rotations and settings persistence")
    parser.add_argument("--menu-orientation", action="store_true", help="Check physical menu labels/actions in all rotations independently of reader preferences; captures via --about-captures")
    parser.add_argument("--home-swipe", action="store_true", help="Check bottom-edge Home swipes, ordinary list swipes, and reader menu gestures on touch devices")
    parser.add_argument("--home-cover-menus", action="store_true", help="Check long-pressing Home covers in all themes (X4 Pro)")
    parser.add_argument("--home-themes", action="store_true", help="Compare drawer theme changes with fresh Home renders (X4 Pro)")
    parser.add_argument("--no-build", dest="build", action="store_false", help="Run the existing simulator binary")
    parser.add_argument("--window", dest="headless", action="store_false", help="Show the SDL window instead of using dummy video")
    parser.set_defaults(build=True, headless=True)
    args = parser.parse_args()
    if args.relayout_edge_swipe:
        if args.env != "x4-pro-simulator":
            parser.error("--relayout-edge-swipe requires --env x4-pro-simulator")
        args.relayout_window = True
    if args.relayout_publisher and (not args.relayout_window or args.relayout_styled != "preview" or
                                    args.env != "x4-pro-simulator" or Path(args.book) != DEFAULT_BOOK):
        parser.error("--relayout-publisher requires the X4 Pro simulator's generated styled preview fixture")
    if args.truncate_recents and not args.recent_books:
        parser.error("--truncate-recents requires --recent-books")
    if args.next_chapter_prefetch and args.book == str(DEFAULT_BOOK):
        args.book = str(ROOT / "test" / "epubs" / "font-prewarm-benchmark.epub")
    if args.touch_availability and args.env not in ("sticky-simulator", "x4-pro-simulator"):
        parser.error("--touch-availability requires a touch simulator")
    if args.settings_tab_swipes and args.env not in ("x4-pro-simulator", "sticky-simulator", "metalio-eink4-plus-simulator"):
        parser.error("--settings-tab-swipes requires a touch simulator profile")
    if args.settings_tabs and args.env != "metalio-eink4-plus-simulator":
        parser.error("--settings-tabs requires --env metalio-eink4-plus-simulator")
    if args.settings_back and args.env not in ("x4-pro-simulator", "sticky-simulator", "metalio-eink4-plus-simulator"):
        parser.error("--settings-back requires a touch simulator profile")
    if args.font_browser_return and (not args.font_dir or not args.font_family):
        parser.error("--font-browser-return requires --font-dir and --font-family")
    if args.reader_font_layout and (args.env != "x4-pro-simulator" or not args.font_dir or not args.font_family):
        parser.error("--reader-font-layout requires --env x4-pro-simulator, --font-dir and --font-family")
    if (args.asset_snapshot or args.asset_hyphenation_only or args.asset_captures or args.asset_expect_translation_rejection or args.asset_empty_catalog or args.asset_save_failure) and not args.asset_downloads:
        parser.error("asset fixture/capture options require --asset-downloads")
    if args.asset_expect_translation_rejection and (args.asset_hyphenation_only or not args.asset_snapshot):
        parser.error("--asset-expect-translation-rejection requires a snapshot and the translation stage")
    if args.asset_empty_catalog and (args.asset_expect_translation_rejection or args.asset_hyphenation_only):
        parser.error("--asset-empty-catalog is a separate scenario")
    if args.asset_save_failure and (args.asset_expect_translation_rejection or args.asset_hyphenation_only or args.asset_empty_catalog):
        parser.error("--asset-save-failure requires a successful translation stage")
    if args.asset_downloads and args.hyphenation:
        parser.error("--asset-downloads and --hyphenation are separate smoke scenarios")
    if args.c3_font_sizes and args.env not in ("simulator", "simulator-X3") and not (args.font_dir and args.font_family):
        parser.error("--bitmap-font-sizes on S3 requires --font-dir and --font-family with cpfont fixtures")
    if args.cpfont_heading_sizes and not (args.c3_font_sizes and args.font_dir and args.font_family):
        parser.error("--cpfont-heading-sizes requires --c3-font-sizes, --font-dir and --font-family")
    if args.font_cache_identity and not (args.font_dir and args.font_family):
        parser.error("--font-cache-identity requires --font-dir and --font-family with 14/17/21pt cpfonts")
    if args.font_size_book and not args.c3_font_sizes:
        parser.error("--font-size-book requires --c3-font-sizes")
    if args.language_file and not args.language_installer:
        parser.error("--language-file requires --language-installer")
    return args


def main() -> int:
    return run_smoke(parse_args())


if __name__ == "__main__":
    raise SystemExit(main())
