#!/usr/bin/env python3
"""Check final ESP-IDF application images and record their CI build identity.

Firmware assets are raw app images, not full-flash bundles. We do not use
firmware names or PlatformIO environment names as proof of chip/board identity.
The JSON sidecars are integrity records from the build job, not signatures.
"""

import argparse
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys


@dataclass(frozen=True)
class Device:
    name: str
    board: str
    chip_id: int
    chip: str
    elf_machine: int
    partition_file: str


DEVICES = {
    "default": Device("x3-x4", "x4", 5, "esp32c3", 243, "partitions.csv"),
    "sticky": Device("sticky", "sticky", 9, "esp32s3", 94, "partitions.csv"),
    "x4-pro": Device("x4-pro", "x4pro", 9, "esp32s3", 94, "partitions.csv"),
    "x4-classic": Device("x4-classic", "x4c", 9, "esp32s3", 94, "partitions.csv"),
    "picco": Device("picco", "picco", 9, "esp32s3", 94, "partitions_picco.csv"),
    "eego_a4": Device("eego_a4", "eego_a4", 9, "esp32s3", 94, "partitions.csv"),
}

# These tables are also contracts with the stock bootloaders/app-only updater.
# Picco's factory recovery partition must never be counted as an update slot.
STANDARD_SLOTS = [("app0", 0x10, 0x10000, 0x640000), ("app1", 0x11, 0x650000, 0x640000)]
PICCO_SLOTS = [("safeboot", 0, 0x20000, 0xC0000), ("app", 0x10, 0xE0000, 0xE70000)]
STANDARD_DATA = [
    ("nvs", 2, 0x9000, 0x5000), ("otadata", 0, 0xE000, 0x2000),
    ("spiffs", 0x82, 0xC90000, 0x360000), ("coredump", 3, 0xFF0000, 0x10000),
]
PICCO_DATA = [
    ("nvs", 2, 0x9000, 0xC000), ("otadata", 0, 0x15000, 0x2000),
    ("spiffs", 0x82, 0xF50000, 0x80000), ("coredump", 3, 0xFD0000, 0x10000),
]
BOARD_TAG = re.compile(rb"CROSSPOINT-BOARD-V1:([A-Za-z0-9_-]{1,32});")
SHA256 = re.compile(r"[0-9a-f]{64}")
COMMIT = re.compile(r"[0-9a-f]{40}")
APP_DESCRIPTION_MAGIC = 0xABCD5432


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def parse_image(data, device):
    # 24-byte ESP image header, followed by <address, length> segment headers.
    require(len(data) >= 24 and data[0] == 0xE9, "not an ESP application image")
    require(0 < data[1] <= 16 and data[23] == 1, "invalid segment count or missing image digest")
    require(struct.unpack_from("<H", data, 12)[0] == device.chip_id, f"wrong image chip; expected {device.chip}")
    position = 24
    segments = []
    for _ in range(data[1]):
        require(position + 8 <= len(data), "truncated segment header")
        size, = struct.unpack_from("<I", data, position + 4)
        position += 8
        require(size % 4 == 0 and size <= len(data) - position, "invalid segment length")
        segments.append(data[position:position + size])
        position += size
    payload_end = (position + 16) & ~15
    require(payload_end + 32 == len(data), "truncated image or unexpected trailing data")
    require(hashlib.sha256(data[:payload_end]).digest() == data[payload_end:], "ESP image SHA-256 mismatch")
    # The checksum XOR covers segment data, not its headers or the padding.
    checksum = 0xEF
    for segment in segments:
        # Fold words in Python's C bigint implementation before folding bytes.
        unaligned_tail = len(segment) % 8
        if unaligned_tail:
            checksum ^= int.from_bytes(segment[-unaligned_tail:], "little")
            segment = segment[:-unaligned_tail]
        for (word,) in struct.iter_unpack("<Q", segment):
            checksum ^= word
    checksum ^= checksum >> 32
    checksum ^= checksum >> 16
    checksum ^= checksum >> 8
    require(checksum & 0xFF == data[payload_end - 1], "ESP image checksum mismatch")
    first = segments[0]
    require(len(first) >= 256 and struct.unpack_from("<I", first)[0] == APP_DESCRIPTION_MAGIC,
            "missing ESP-IDF app description")
    # The project name is supplied by the linked ESP-IDF SDK, not the output filename.
    # Check the SDK mode independently of the chip and board. A locally rebuilt
    # S3 framework can produce a valid-looking X4 Pro app that is not a stock build.
    sdk_project = first[48:80].split(b"\0", 1)[0]
    expected_project = b"crossink" if device.name in ("x3-x4", "sticky") else b"arduino-lib-builder"
    require(sdk_project.lower() == expected_project, f"unexpected SDK build mode for {device.name}")
    # esp_app_desc_t stores the complete SHA-256 of the original ELF at byte 144.
    elf_sha = first[144:176].hex()
    require(elf_sha != "0" * 64, "ELF digest absent from application descriptor")
    tags = {match.group(1).decode("ascii") for segment in segments for match in BOARD_TAG.finditer(segment)}
    require(tags == {device.board}, f"wrong/missing image board tag; expected {device.board}")
    return elf_sha, sdk_project.decode("ascii")


def parse_partitions(data, device, image_size):
    require(len(data) == 0xC00, "unexpected ESP-IDF partition table size")
    slots = []
    stores = []
    ranges = []
    for pos in range(0, len(data), 32):
        entry = data[pos:pos + 32]
        if entry[:16] == b"\xeb\xeb" + b"\xff" * 14:
            # ESP-IDF's partition-table format uses an MD5 footer for integrity.
            require(hashlib.md5(data[:pos], usedforsecurity=False).digest() == entry[16:],
                    "partition table MD5 mismatch")
            require(all(byte == 0xFF for byte in data[pos + 32:]), "unexpected partition data after MD5")
            break
        magic, kind, subtype, offset, size, name, flags = struct.unpack("<HBBII16sI", entry)
        require(magic == 0x50AA and kind in (0, 1) and flags == 0
                and offset >= 0x9000 and size and offset + size <= 0x1000000,
                "invalid entry in partition table")
        ranges.append((offset, offset + size))
        (slots if kind == 0 else stores).append((name.split(b"\0", 1)[0].decode("ascii"), subtype, offset, size))
    else:
        raise ValueError("partition table MD5 missing")
    ordered = sorted(ranges)
    require(all(left[1] <= right[0] for left, right in zip(ordered, ordered[1:])), "overlapping partitions")
    expected = PICCO_SLOTS if device.name == "picco" else STANDARD_SLOTS
    require(slots == expected, f"unexpected application slot layout for {device.name}")
    require(stores == (PICCO_DATA if device.name == "picco" else STANDARD_DATA),
            f"unexpected data partition layout for {device.name}")
    require(image_size <= min(size for _, subtype, _, size in slots if subtype >= 0x10),
            "firmware does not fit in the selected application slots")
    return [{"name": name, "subtype": subtype, "offset": offset, "size": size}
            for name, subtype, offset, size in slots]


def run(repo, *command):
    return subprocess.check_output(command, cwd=repo, stderr=subprocess.PIPE)


def sdk_pin(repo, source):
    require(COMMIT.fullmatch(source), "expected an exact source commit")
    require(run(repo, "git", "rev-parse", "HEAD").decode().strip() == source, "source checkout mismatch")
    row = run(repo, "git", "ls-tree", source, "freeink-sdk").decode().split()
    require(len(row) == 4 and row[:2] == ["160000", "commit"] and COMMIT.fullmatch(row[2]),
            "missing FreeInk SDK gitlink")
    return row[2]


def verify_checkout(repo, source):
    pin = sdk_pin(repo, source)
    require(run(repo / "freeink-sdk", "git", "rev-parse", "HEAD").decode().strip() == pin, "SDK pin mismatch")
    status = run(repo, "git", "submodule", "status", "--recursive").decode().splitlines()
    require(status and all(line.startswith(" ") for line in status), "missing or mismatched submodule checkout")
    require(not run(repo, "git", "status", "--porcelain", "--untracked-files=no", "--ignore-submodules=none"),
            "tracked source files changed during the release build")
    return pin


def packages_from_listing(listing):
    # Publish only names and versions, never descriptions, local paths, or URLs.
    listing = re.sub(r"\x1b\[[0-9;]*m", "", listing)
    return sorted({(m[1], m[2]) for m in re.finditer(
        r"^(?:Platform\s+|[│├└─\s]+)([\w.-]+)\s+@\s+([\w.+-]+)(?:\s|$)", listing, re.MULTILINE)})


def collect_build_inputs(repo, env, device):
    packages = packages_from_listing(run(repo, "pio", "pkg", "list", "-e", env).decode())
    names = {name for name, _ in packages}
    toolchain = "toolchain-riscv32-esp" if device.chip_id == 5 else "toolchain-xtensa-esp-elf"
    require({"espressif32", toolchain, "framework-arduinoespressif32",
             "framework-arduinoespressif32-libs"} <= names, "resolved platform/toolchain inventory incomplete")
    core_version = re.fullmatch(r"PlatformIO Core, version ([0-9]+(?:\.[0-9]+){2}[\w.+-]*)",
                                run(repo, "pio", "--version").decode().strip())
    require(core_version and core_version[1] == "6.1.19", "unexpected PlatformIO Core version; release requires 6.1.19")
    effective = run(repo, "pio", "project", "config", "--json-output")
    env_config = dict(dict(json.loads(effective))[f"env:{env}"])
    configs = {}
    for path in ["platformio.ini", "platformio.local.ini", "sdkconfig.defaults", f"sdkconfig.{env}",
                 device.partition_file]:
        candidate = repo / path
        if candidate.is_file():
            configs[path] = digest(candidate.read_bytes())
    # Builds using the prebuilt Arduino SDK may not emit sdkconfig.<env>.
    # Record the package config independently when available.
    core_dir = Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio"))
    package = core_dir / "packages/framework-arduinoespressif32-libs" / device.chip
    sdk_files = ["sdkconfig", "dependencies.lock", "versions.txt", "include/sdkconfig.h"]
    memory_type = env_config.get("board_build.arduino.memory_type", "")
    if re.fullmatch(r"[a-z0-9_]+", memory_type):
        sdk_files.append(f"{memory_type}/include/sdkconfig.h")
    for name in sdk_files:
        candidate = package / name
        if candidate.is_file():
            configs[f"package/{name}"] = digest(candidate.read_bytes())
    require(f"sdkconfig.{env}" in configs or "package/sdkconfig" in configs, "no SDK build configuration found")
    return {
        "platformio_core": core_version[1],
        "packages": dict(packages),
        "config_sha256": configs,
        "effective_platformio_sha256": digest(effective),
        "workflow_build_options_sha256": digest(json.dumps(
            {key: os.environ[key] for key in
             ("CROSSINK_RELEASE_VERSION", "CROSSINK_RC_BRANCH", "CROSSINK_RC_HASH",
              "CROSSINK_ASSET_BASE_URL", "CROSSINK_FONT_BASE_URL") if key in os.environ},
            sort_keys=True).encode()),
    }


def record(repo, env, source, binary, elf, partitions, bootloader):
    device = DEVICES[env]
    pin = verify_checkout(repo, source)
    data = binary.read_bytes()
    elf_sha, sdk_project = parse_image(data, device)
    elf_data = elf.read_bytes()
    require(len(elf_data) >= 20 and elf_data[:6] == b"\x7fELF\x01\x01"
            and struct.unpack_from("<H", elf_data, 18)[0] == device.elf_machine, "wrong ELF architecture")
    require(digest(elf_data) == elf_sha, "binary does not match the supplied ELF")
    partition_bytes = partitions.read_bytes()
    slots = parse_partitions(partition_bytes, device, len(data))
    return {
        "schema": 1,
        "source_commit": source,
        "freeink_sdk_commit": pin,
        "environment": env,
        "device": device.name,
        "board": device.board,
        "chip": device.chip,
        "chip_id": device.chip_id,
        "firmware": binary.name,
        "firmware_size": len(data),
        "firmware_sha256": digest(data),
        "elf_sha256": elf_sha,
        "sdk_project": sdk_project,
        "partition_sha256": digest(partition_bytes),
        "bootloader_sha256": digest(bootloader.read_bytes()),
        "app_partitions": slots,
        "build_inputs": collect_build_inputs(repo, env, device),
    }


def verify_bundle(directory, suffix, source, pin):
    require(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]*", suffix), "invalid release asset suffix")
    expected_names = {f"firmware-{device.name}-{suffix}.bin" for device in DEVICES.values()}
    require({p.name for p in directory.glob("*.bin")} == expected_names, "incomplete or unexpected firmware asset set")
    require({p.name for p in directory.glob("*.bin.provenance.json")}
            == {f"{name}.provenance.json" for name in expected_names}, "incomplete or unexpected provenance set")
    for env, device in DEVICES.items():
        name = f"firmware-{device.name}-{suffix}.bin"
        info = json.loads((directory / f"{name}.provenance.json").read_text())
        data = (directory / name).read_bytes()
        elf_sha, sdk_project = parse_image(data, device)
        expected = {
            "schema": 1, "source_commit": source, "freeink_sdk_commit": pin, "environment": env,
            "device": device.name, "board": device.board, "chip": device.chip, "chip_id": device.chip_id,
            "firmware": name, "firmware_size": len(data), "firmware_sha256": digest(data), "elf_sha256": elf_sha,
            "sdk_project": sdk_project,
        }
        require(all(info.get(k) == v for k, v in expected.items()), f"provenance mismatch: {name}")
        slots = PICCO_SLOTS if device.name == "picco" else STANDARD_SLOTS
        expected_slots = [{"name": n, "subtype": t, "offset": o, "size": s} for n, t, o, s in slots]
        require(info.get("app_partitions") == expected_slots, f"unexpected provenance partition layout: {name}")
        require(len(data) <= min(s for _, t, _, s in slots if t >= 0x10), f"firmware oversized: {name}")
        for key in ("partition_sha256", "bootloader_sha256"):
            require(isinstance(info.get(key), str) and SHA256.fullmatch(info[key]), f"{key} missing: {name}")
        require(isinstance(info.get("build_inputs"), dict) and info["build_inputs"], f"build inputs missing: {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    for command in ("record", "verify"):
        args = sub.add_parser(command)
        args.add_argument("--repo", type=Path, default=Path.cwd())
        args.add_argument("--source", required=True)
        if command == "record":
            args.add_argument("--environment", required=True, choices=DEVICES)
            args.add_argument("--binary", required=True, type=Path)
            args.add_argument("--elf", required=True, type=Path)
            args.add_argument("--partitions", required=True, type=Path)
            args.add_argument("--bootloader", required=True, type=Path)
        else:
            args.add_argument("--directory", required=True, type=Path)
            args.add_argument("--suffix", required=True)
    args = parser.parse_args()
    try:
        if args.command == "record":
            info = record(args.repo, args.environment, args.source, args.binary, args.elf, args.partitions, args.bootloader)
            sidecar = args.binary.with_name(f"{args.binary.name}.provenance.json")
            sidecar.write_text(json.dumps(info, indent=2, sort_keys=True) + "\n")
            print(f"Verified application image, ELF, board, and partition layout: {args.binary.name}")
        else:
            pin = sdk_pin(args.repo, args.source)
            verify_bundle(args.directory, args.suffix, args.source, pin)
            print(f"Verified all {len(DEVICES)} firmware artifacts for {args.source}")
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        # Do not print failed command output; it may include effective config.
        print(f"Firmware release verification failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
