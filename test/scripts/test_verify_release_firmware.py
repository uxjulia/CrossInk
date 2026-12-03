"""Host QA for release image/provenance validation. No device or CI calls."""

import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import verify_release_firmware as v


SOURCE = "1" * 40
SDK = "2" * 40
SUFFIX = "v2.1.0"


def make_elf(device):
    header = bytearray(b"\x7fELF\x01\x01" + b"\0" * 14)
    struct.pack_into("<H", header, 18, device.elf_machine)
    return bytes(header) + b"test ELF body"


def make_image(device, *, elf=None, board=None, chip=None, sdk=None):
    if elf is None:
        elf = make_elf(device)
    if board is None:
        board = device.board.encode()
    if sdk is None:
        sdk = b"crossink" if device.name in ("x3-x4", "sticky") else b"arduino-lib-builder"
    desc = bytearray(256)
    struct.pack_into("<I", desc, 0, v.APP_DESCRIPTION_MAGIC)
    desc[48:48 + len(sdk)] = sdk
    desc[144:176] = hashlib.sha256(elf).digest()
    segment = bytes(desc) + b"CROSSPOINT-BOARD-V1:" + board + b";"
    segment += b"\0" * (-len(segment) % 4)
    header = bytearray(24)
    header[0], header[1], header[23] = 0xE9, 1, 1
    struct.pack_into("<H", header, 12, device.chip_id if chip is None else chip)
    body = bytes(header) + struct.pack("<II", 0x3C000020, len(segment)) + segment
    checksum = 0xEF
    for byte in segment:
        checksum ^= byte
    body += b"\0" * (15 - len(body) % 16) + bytes([checksum])
    return body + hashlib.sha256(body).digest()


def make_partitions(device, *, bad_ota_offset=False):
    if device.name == "picco":
        slots, stores = v.PICCO_SLOTS, v.PICCO_DATA
    else:
        slots, stores = v.STANDARD_SLOTS, v.STANDARD_DATA
    entries = bytearray()
    for kind, layout in ((0, slots), (1, stores)):
        for name, subtype, offset, size in layout:
            if name == "otadata" and bad_ota_offset:
                offset -= 0x1000
            entries += struct.pack("<HBBII16sI", 0x50AA, kind, subtype, offset, size, name.encode(), 0)
    entries += b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(entries, usedforsecurity=False).digest()
    return entries.ljust(0xC00, b"\xff")


class ReleaseArtifactTest(unittest.TestCase):
    def test_every_matrix_environment(self):
        for env, device in v.DEVICES.items():
            with self.subTest(environment=env):
                image = make_image(device)
                self.assertEqual(v.parse_image(image, device)[0], v.digest(make_elf(device)))
                self.assertEqual(len(v.parse_partitions(make_partitions(device), device, len(image))), 2)

    def test_ci_repository_name_case(self):
        device = v.DEVICES["default"]
        image = make_image(device, sdk=b"CrossInk")
        self.assertEqual(v.parse_image(image, device)[1], "CrossInk")

    def test_wrong_chip_board_and_same_board_wrong_sdk(self):
        device = v.DEVICES["x4-pro"]
        for name, image in [
            ("chip", make_image(device, chip=5)),
            ("board", make_image(device, board=b"x4c")),
            ("board", make_image(device, board=b"")),
            ("SDK", make_image(device, sdk=b"crossink")),
        ]:
            with self.subTest(expected=name), self.assertRaisesRegex(ValueError, name):
                v.parse_image(image, device)

    def test_damage_truncation_and_nonstandard_checksum(self):
        device = v.DEVICES["default"]
        image = make_image(device)
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            v.parse_image(image[:-1] + bytes([image[-1] ^ 1]), device)
        with self.assertRaisesRegex(ValueError, "truncated"):
            v.parse_image(image[:-1], device)
        body = image[:-33] + bytes([image[-33] ^ 1])
        with self.assertRaisesRegex(ValueError, "checksum"):
            v.parse_image(body + hashlib.sha256(body).digest(), device)

    def test_picco_safeboot_is_not_a_capacity_limit(self):
        device = v.DEVICES["picco"]
        partitions = make_partitions(device)
        v.parse_partitions(partitions, device, 0xE70000)
        with self.assertRaisesRegex(ValueError, "does not fit"):
            v.parse_partitions(partitions, device, 0xE70001)
        with self.assertRaisesRegex(ValueError, "app.*layout"):
            v.parse_partitions(partitions, v.DEVICES["x4-pro"], 0x80000)

    def test_partition_overlap_or_corrupted_footer(self):
        device = v.DEVICES["x4-pro"]
        with self.assertRaisesRegex(ValueError, "overlapping"):
            v.parse_partitions(make_partitions(device, bad_ota_offset=True), device, 1000000)
        partition = make_partitions(device)
        partition[14] ^= 1
        with self.assertRaisesRegex(ValueError, "MD5"):
            v.parse_partitions(partition, device, 1000000)

    def test_resolved_inventory_does_not_publish_locations(self):
        listing = """Platform espressif32 @ 55.3.311 (required: https://a.example/token)
├── framework-arduinoespressif32 @ 3.3.11 (required: /local/path)
│   └── framework-arduinoespressif32-libs @ 5.5.5+sha.b774170ff46
└── toolchain-xtensa-esp-elf @ 14.2.0+20260121
"""
        packages = dict(v.packages_from_listing(listing))
        self.assertEqual(len(packages), 4)
        self.assertEqual(packages["framework-arduinoespressif32-libs"], "5.5.5+sha.b774170ff46")
        self.assertNotIn("path", json.dumps(packages))

    def test_exact_checkout_and_gitlink_not_directory_name(self):
        def git(path, *args):
            return subprocess.check_output(["git", "-C", str(path), *args],
                                           stderr=subprocess.PIPE, text=True).strip()

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sdk = root / "sdk"
            app = root / "app"
            for path in (sdk, app):
                path.mkdir()
                git(path, "init", "-q")
                git(path, "config", "user.name", "Fixture")
                git(path, "config", "user.email", "fixture@example.invalid")
                git(path, "config", "commit.gpgsign", "false")
            (sdk / "input.txt").write_text("first SDK")
            git(sdk, "add", ".")
            git(sdk, "commit", "-qm", "SDK pin")
            git(app, "-c", "protocol.file.allow=always", "submodule", "add", "-q", str(sdk), "freeink-sdk")
            git(app, "commit", "-qm", "Source pin")
            source = git(app, "rev-parse", "HEAD")
            pin = git(sdk, "rev-parse", "HEAD")
            self.assertEqual(v.verify_checkout(app, source), pin)
            with self.assertRaisesRegex(ValueError, "source checkout"):
                v.verify_checkout(app, "0" * 40)
            (app / "freeink-sdk/input.txt").write_text("dirty SDK")
            with self.assertRaisesRegex(ValueError, "tracked source"):
                v.verify_checkout(app, source)
            git(app / "freeink-sdk", "restore", "input.txt")
            git(sdk, "commit", "--allow-empty", "-qm", "wrong SDK")
            git(app / "freeink-sdk", "fetch", "-q")
            git(app / "freeink-sdk", "checkout", "-q", git(sdk, "rev-parse", "HEAD"))
            with self.assertRaisesRegex(ValueError, "SDK pin mismatch"):
                v.verify_checkout(app, source)

    def test_complete_release_and_reverification_failures(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            elf = root / "test.elf"
            partition = root / "partitions.aux"
            bootloader = root / "bootloader.aux"
            bootloader.write_bytes(b"fixture loader")
            for env, device in v.DEVICES.items():
                asset = root / f"firmware-{device.name}-{SUFFIX}.bin"
                elf.write_bytes(make_elf(device))
                partition.write_bytes(make_partitions(device))
                asset.write_bytes(make_image(device))
                with patch.object(v, "verify_checkout", return_value=SDK), patch.object(
                    v, "collect_build_inputs", return_value={"config_sha256": "test"}
                ):
                    manifest = v.record(root, env, SOURCE, asset, elf, partition, bootloader)
                    asset.with_suffix(".bin.provenance.json").write_text(json.dumps(manifest))
                    elf.write_bytes(make_elf(device) + b"mismatch")
                    with self.assertRaisesRegex(ValueError, "does not match"):
                        v.record(root, env, SOURCE, asset, elf, partition, bootloader)
            v.verify_bundle(root, SUFFIX, SOURCE, SDK)
            with self.assertRaisesRegex(ValueError, "provenance mismatch"):
                v.verify_bundle(root, SUFFIX, "0" * 40, SDK)
            asset.unlink()
            with self.assertRaisesRegex(ValueError, "asset set"):
                v.verify_bundle(root, SUFFIX, SOURCE, SDK)


if __name__ == "__main__":
    unittest.main()
