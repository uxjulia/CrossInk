"""Host QA for release image/provenance validation. No device or CI calls."""

import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib
import zipfile
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import verify_release_firmware as v


SOURCE = "1" * 40
SDK = "2" * 40
SUFFIX = "v2.1.0"
IDF = b"v6.1-803-g94639ab7251"
PINS = {"freeink-sdk": SDK}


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
    desc[112:112 + len(IDF)] = IDF
    desc[144:176] = hashlib.sha256(elf).digest()
    segment = bytes(desc) + b"CROSSPOINT-BOARD-V1:" + board + b";"
    return make_esp_image(segment, device.chip_id if chip is None else chip)


def make_esp_image(segment, chip):
    segment += b"\0" * (-len(segment) % 4)
    header = bytearray(24)
    header[0], header[1], header[23] = 0xE9, 1, 1
    struct.pack_into("<H", header, 12, chip)
    body = bytes(header) + struct.pack("<II", 0x3C000020, len(segment)) + segment
    checksum = 0xEF
    for byte in segment:
        checksum ^= byte
    body += b"\0" * (15 - len(body) % 16) + bytes([checksum])
    return body + hashlib.sha256(body).digest()


def make_bootloader(device, *, idf=IDF, chip=None):
    return make_esp_image(b"\x50\0\0\0\x01\0\0\0" + idf + b"\0" * (32 - len(idf)),
                          device.chip_id if chip is None else chip)


def make_boot_app0(*, sequence=1, state=0xFFFFFFFF, dirty_second=False, zero_second=True):
    data = bytearray(b"\xff" * 0x2000)
    struct.pack_into("<I", data, 0, sequence)
    struct.pack_into("<II", data, 0x18, state, zlib.crc32(data[:4], 0xFFFFFFFF))
    if zero_second:
        data[0x1000:0x1004] = bytes(4)
    if dirty_second:
        data[0x1004] = 0
    return bytes(data)


def make_partitions(device, *, bad_ota_offset=False):
    slots, stores = v.partition_layout(device)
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

    def test_s31_bootloader_provenance(self):
        device = v.DEVICES["metalio-eink4-plus"]
        image = make_image(device)
        v.verify_bootloader(make_bootloader(device), image, device)
        with self.assertRaisesRegex(ValueError, "wrong image chip"):
            v.verify_bootloader(make_bootloader(device, chip=9), image, device)
        with self.assertRaisesRegex(ValueError, "same ESP-IDF"):
            v.verify_bootloader(make_bootloader(device, idf=b"v6.1-other"), image, device)
        with self.assertRaisesRegex(ValueError, "overlaps partition"):
            v.verify_bootloader(make_bootloader(device) + bytes(0x6000), image, device)

    def test_s31_ota_initializer_requires_a_valid_app0_record(self):
        device = v.DEVICES["metalio-eink4-plus"]
        correct = make_boot_app0()
        v.verify_boot_app0(correct, device)
        v.verify_boot_app0(make_boot_app0(zero_second=False), device)
        wrong_crc = correct[:0x1C] + bytes(4) + correct[0x20:]
        for invalid in (b"\xff" * len(correct), make_boot_app0(sequence=2),
                        make_boot_app0(state=3), make_boot_app0(state=4),
                        make_boot_app0(dirty_second=True), wrong_crc):
            with self.assertRaisesRegex(ValueError, "select app0"):
                v.verify_boot_app0(invalid, device)

    def test_rc_workflow_can_verify_sources_before_s31_support(self):
        path = Path(".")
        with patch.object(v, "run", return_value=b"[env:default]"):
            self.assertEqual(len(v.enabled_devices(path, SOURCE)), 6)
        prefix = "[metalio_eink4_plus]\nboard_build.partitions = "
        suffix = "\n[env:metalio-eink4-plus]\nextends = metalio_eink4_plus\n"
        for filename in ("partitions.csv", "partitions_metalio_eink4_plus.csv"):
            with self.subTest(partition_file=filename), patch.object(
                v, "run", return_value=(prefix + filename + suffix).encode()
            ):
                devices = v.enabled_devices(path, SOURCE)
                self.assertEqual(len(devices), 7)
                self.assertEqual(devices["metalio-eink4-plus"].partition_file, filename)
        with patch.object(v, "run", return_value=(prefix + "unknown.csv" + suffix).encode()):
            with self.assertRaisesRegex(ValueError, "unrecognized Metalio partition"):
                v.enabled_devices(path, SOURCE)
        with patch.object(v, "run", return_value=b"[env:metalio-eink4-plus]"):
            with self.assertRaisesRegex(ValueError, "profile missing"):
                v.enabled_devices(path, SOURCE)

    def test_metalio_partition_layout_matches_crosspoint_and_rejects_wrong_profile(self):
        device = v.DEVICES["metalio-eink4-plus"]
        legacy = v.replace(device, partition_file="partitions.csv")
        self.assertEqual(v.partition_layout(device), (
            [("app0", 0x10, 0x10000, 0x7B0000), ("app1", 0x11, 0x7C0000, 0x7B0000)],
            [("nvs", 2, 0x9000, 0x5000), ("otadata", 0, 0xE000, 0x2000),
             ("spiffs", 0x82, 0xF70000, 0x80000), ("coredump", 3, 0xFF0000, 0x10000)],
        ))
        expanded = make_partitions(device)
        standard = make_partitions(legacy)
        v.parse_partitions(expanded, device, 0x7B0000)
        v.parse_partitions(standard, legacy, 0x640000)
        with self.assertRaisesRegex(ValueError, "does not fit"):
            v.parse_partitions(expanded, device, 0x7B0001)
        with self.assertRaisesRegex(ValueError, "does not fit"):
            v.parse_partitions(standard, legacy, 0x640001)
        with self.assertRaisesRegex(ValueError, "application slot layout"):
            v.parse_partitions(standard, device, 0x10000)
        with self.assertRaisesRegex(ValueError, "application slot layout"):
            v.parse_partitions(expanded, legacy, 0x10000)
        with self.assertRaisesRegex(ValueError, "application slot layout"):
            v.parse_partitions(expanded, v.DEVICES["x4-pro"], 0x10000)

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
            ota_initial = make_boot_app0()
            for env, device in v.DEVICES.items():
                asset = root / f"firmware-{device.name}-{SUFFIX}.bin"
                elf.write_bytes(make_elf(device))
                partition.write_bytes(make_partitions(device))
                bootloader.write_bytes(make_bootloader(device))
                boot_app0 = None
                if device.boot_app0_size is not None:
                    boot_app0 = root / f"boot-app0-{device.name}-{SUFFIX}.bin"
                    boot_app0.write_bytes(ota_initial)
                if device.bootloader_offset is not None:
                    (root / f"bootloader-{device.name}-{SUFFIX}.bin").write_bytes(bootloader.read_bytes())
                    (root / f"partitions-{device.name}-{SUFFIX}.bin").write_bytes(partition.read_bytes())
                asset.write_bytes(make_image(device))
                with patch.object(v, "verify_checkout", return_value=PINS[device.sdk_path]), patch.object(
                    v, "collect_build_inputs", return_value={"config_sha256": "test"}
                ), patch.object(v, "enabled_devices", return_value=v.DEVICES):
                    manifest = v.record(root, env, SOURCE, asset, elf, partition, bootloader, boot_app0)
                    asset.with_suffix(".bin.provenance.json").write_text(json.dumps(manifest))
                    elf.write_bytes(make_elf(device) + b"mismatch")
                    with self.assertRaisesRegex(ValueError, "does not match"):
                        v.record(root, env, SOURCE, asset, elf, partition, bootloader, boot_app0)
            def check_archive(tag):
                archive = root / f"metalio-eink4-plus-inky-asset-{tag}.zip"
                expected = [f"{kind}-metalio-eink4-plus-{tag}.bin"
                            for kind in ("firmware", "bootloader", "partitions", "boot-app0")]
                with zipfile.ZipFile(archive) as package:
                    self.assertEqual(package.namelist(), expected)
                    for name in expected:
                        self.assertEqual(v.digest(package.read(name)), v.digest((root / name).read_bytes()))
                        self.assertEqual(package.getinfo(name).date_time, (1980, 1, 1, 0, 0, 0))
                    self.assertIsNone(package.testzip())
                return archive

            v.verify_bundle(root, SUFFIX, SOURCE, PINS, package_inky=True)
            archive = check_archive(SUFFIX)
            original_zip = archive.read_bytes()
            with self.assertRaisesRegex(ValueError, "existing Inky archive"):
                v.verify_bundle(root, SUFFIX, SOURCE, PINS, package_inky=True)
            archive.unlink()
            v.verify_bundle(root, SUFFIX, SOURCE, PINS, package_inky=True)
            archive = check_archive(SUFFIX)
            self.assertEqual(archive.read_bytes(), original_zip)
            archive.unlink()
            extra = root / f"bootloader-metalio-eink4-plus-wrong-{SUFFIX}.bin"
            extra.write_bytes(make_bootloader(v.DEVICES["metalio-eink4-plus"]))
            with self.assertRaisesRegex(ValueError, "asset set"):
                v.verify_bundle(root, SUFFIX, SOURCE, PINS, package_inky=True)
            extra.unlink()
            self.assertFalse(archive.exists())
            with self.assertRaisesRegex(ValueError, "provenance mismatch"):
                v.verify_bundle(root, SUFFIX, "0" * 40, PINS, package_inky=True)
            self.assertFalse(archive.exists())
            wrong_pins = {"freeink-sdk": "3" * 40}
            with self.assertRaisesRegex(ValueError, "provenance mismatch"):
                v.verify_bundle(root, SUFFIX, SOURCE, wrong_pins)
            metalio_loader = root / f"bootloader-metalio-eink4-plus-{SUFFIX}.bin"
            original_loader = metalio_loader.read_bytes()
            metalio_loader.write_bytes(b"not the matching loader")
            with self.assertRaisesRegex(ValueError, "companion image provenance"):
                v.verify_bundle(root, SUFFIX, SOURCE, PINS)
            metalio_loader.write_bytes(original_loader)

            ota_asset = root / f"boot-app0-metalio-eink4-plus-{SUFFIX}.bin"
            ota_asset.write_bytes(make_boot_app0(state=2))
            with self.assertRaisesRegex(ValueError, "boot_app0 companion provenance"):
                v.verify_bundle(root, SUFFIX, SOURCE, PINS)
            ota_asset.write_bytes(ota_initial[:-1])
            with self.assertRaisesRegex(ValueError, "wrong size"):
                v.verify_bundle(root, SUFFIX, SOURCE, PINS)
            ota_asset.write_bytes(ota_initial)
            metadata = root / f"firmware-metalio-eink4-plus-{SUFFIX}.bin.provenance.json"
            original_metadata = metadata.read_text()
            info = json.loads(original_metadata)
            del info["boot_app0_sha256"]
            metadata.write_text(json.dumps(info))
            with self.assertRaisesRegex(ValueError, "boot_app0 companion provenance"):
                v.verify_bundle(root, SUFFIX, SOURCE, PINS)
            metadata.write_text(original_metadata)

            rc_tag = "rc-2.1.0-0123456"
            rc_suffix = "2.1.0-0123456-RC"
            for env, device in v.DEVICES.items():
                old = root / f"firmware-{device.name}-{SUFFIX}.bin"
                new_suffix = rc_tag if device.bootloader_offset is not None else rc_suffix
                new = root / f"firmware-{device.name}-{new_suffix}.bin"
                old.rename(new)
                old_metadata = old.with_suffix(".bin.provenance.json")
                meta = json.loads(old_metadata.read_text())
                meta["firmware"] = new.name
                new.with_suffix(".bin.provenance.json").write_text(json.dumps(meta))
                old_metadata.unlink()
            for kind in ("bootloader", "partitions", "boot-app0"):
                (root / f"{kind}-metalio-eink4-plus-{SUFFIX}.bin").rename(
                    root / f"{kind}-metalio-eink4-plus-{rc_tag}.bin"
                )
            v.verify_bundle(root, rc_suffix, SOURCE, PINS, companion_suffix=rc_tag, package_inky=True)
            check_archive(rc_tag).unlink()
            (root / f"boot-app0-metalio-eink4-plus-{rc_tag}.bin").unlink()
            with self.assertRaisesRegex(ValueError, "asset set"):
                v.verify_bundle(root, rc_suffix, SOURCE, PINS, companion_suffix=rc_tag, package_inky=True)
            self.assertFalse((root / f"metalio-eink4-plus-inky-asset-{rc_tag}.zip").exists())
            for path in root.glob(f"*-metalio-eink4-plus-{rc_tag}.bin*"):
                path.unlink()
            legacy_devices = {env: dev for env, dev in v.DEVICES.items() if env != "metalio-eink4-plus"}
            v.verify_bundle(root, rc_suffix, SOURCE, PINS, devices=legacy_devices,
                            companion_suffix=rc_tag, package_inky=True)
            self.assertFalse((root / f"metalio-eink4-plus-inky-asset-{rc_tag}.zip").exists())


if __name__ == "__main__":
    unittest.main()
