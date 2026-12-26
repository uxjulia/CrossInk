#!/usr/bin/env python3
"""Check final ESP-IDF application images and record their CI build identity.

Firmware assets are raw app images, not full-flash bundles. We do not use
firmware names or PlatformIO environment names as proof of chip/board identity.
The JSON sidecars are integrity records from the build job, not signatures.
"""

import argparse
from dataclasses import dataclass, replace
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import zlib
import zipfile


@dataclass(frozen=True)
class Device:
    name: str
    board: str
    chip_id: int
    chip: str
    elf_machine: int
    partition_file: str
    bootloader_offset: int | None = None
    core_version: str = "6.1.19"
    sdk_path: str = "freeink-sdk"
    boot_app0_size: int | None = None


DEVICES = {
    "default": Device("x3-x4", "x4", 5, "esp32c3", 243, "partitions.csv"),
    "sticky": Device("sticky", "sticky", 9, "esp32s3", 94, "partitions.csv"),
    "x4-pro": Device("x4-pro", "x4pro", 9, "esp32s3", 94, "partitions.csv"),
    "x4-classic": Device("x4-classic", "x4c", 9, "esp32s3", 94, "partitions.csv"),
    "picco": Device("picco", "picco", 9, "esp32s3", 94, "partitions_picco.csv"),
    "eego_a4": Device("eego_a4", "eego_a4", 9, "esp32s3", 94, "partitions.csv"),
    "metalio-eink4-plus": Device("metalio-eink4-plus", "metalio_eink4_plus", 32, "esp32s31", 243,
                                  "partitions_metalio_eink4_plus.csv", bootloader_offset=0x2000, core_version="6.2.0",
                                  boot_app0_size=0x2000),
}

# These tables are also contracts with the stock bootloaders/app-only updater.
# Picco's factory recovery partition must never be counted as an update slot.
STANDARD_SLOTS = [("app0", 0x10, 0x10000, 0x640000), ("app1", 0x11, 0x650000, 0x640000)]
METALIO_SLOTS = [("app0", 0x10, 0x10000, 0x7B0000), ("app1", 0x11, 0x7C0000, 0x7B0000)]
PICCO_SLOTS = [("safeboot", 0, 0x20000, 0xC0000), ("app", 0x10, 0xE0000, 0xE70000)]
STANDARD_DATA = [
    ("nvs", 2, 0x9000, 0x5000), ("otadata", 0, 0xE000, 0x2000),
    ("spiffs", 0x82, 0xC90000, 0x360000), ("coredump", 3, 0xFF0000, 0x10000),
]
METALIO_DATA = [
    ("nvs", 2, 0x9000, 0x5000), ("otadata", 0, 0xE000, 0x2000),
    ("spiffs", 0x82, 0xF70000, 0x80000), ("coredump", 3, 0xFF0000, 0x10000),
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


def parse_esp_segments(data, device):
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
    return segments


def parse_image(data, device):
    segments = parse_esp_segments(data, device)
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


def verify_bootloader(data, application, device):
    require(device.bootloader_offset is not None, "missing board bootloader offset")
    # The ROM's S31 loader starts at 0x2000 and must fit before the partition
    # table at 0x8000. Stock v6.1 bootloaders include an IDF build descriptor.
    require(len(data) <= 0x8000 - device.bootloader_offset, "bootloader overlaps partition table")
    boot_desc = parse_esp_segments(data, device)[0]
    app_desc = parse_esp_segments(application, device)[0]
    require(len(boot_desc) >= 40 and boot_desc[0] == 0x50, "missing ESP-IDF bootloader description")
    boot_sdk = boot_desc[8:40].split(b"\0", 1)[0]
    app_sdk = app_desc[112:144].split(b"\0", 1)[0]
    require(boot_sdk.startswith(b"v6.1") and boot_sdk == app_sdk,
            "S31 bootloader and app must use the same ESP-IDF 6.1 build")


def enabled_devices(repo, source):
    # RC workflow-only rebuilds may select a source before S31 was added, or
    # before its layout changed. Select a known layout from that source, not
    # from the downloaded partition image or its provenance claim.
    config = run(repo, "git", "show", f"{source}:platformio.ini").decode()
    devices = {env: device for env, device in DEVICES.items()
               if device.bootloader_offset is None or re.search(rf"^\[env:{re.escape(env)}\]\s*$", config, re.M)}
    env = "metalio-eink4-plus"
    if env in devices:
        profile = re.search(r"^\[metalio_eink4_plus\][^\S\n]*\n(.*?)(?=^\[|\Z)", config, re.M | re.S)
        require(profile is not None, "Metalio partition profile missing from source")
        fields = re.findall(r"^board_build\.partitions[^\S\n]*=[^\S\n]*([^\s;#]+)", profile[1], re.M)
        require(len(fields) == 1 and fields[0] in ("partitions.csv", "partitions_metalio_eink4_plus.csv"),
                "unrecognized Metalio partition profile in source")
        devices[env] = replace(devices[env], partition_file=fields[0])
    return devices


def partition_layout(device):
    if device.partition_file == "partitions_picco.csv":
        return PICCO_SLOTS, PICCO_DATA
    if device.partition_file == "partitions_metalio_eink4_plus.csv":
        require(device.name == "metalio-eink4-plus", "expanded Metalio partition profile on wrong device")
        return METALIO_SLOTS, METALIO_DATA
    require(device.partition_file == "partitions.csv", "unrecognized partition profile")
    return STANDARD_SLOTS, STANDARD_DATA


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
    expected, expected_data = partition_layout(device)
    require(slots == expected, f"unexpected application slot layout for {device.name}")
    require(stores == expected_data,
            f"unexpected data partition layout for {device.name}")
    require(image_size <= min(size for _, subtype, _, size in slots if subtype >= 0x10),
            "firmware does not fit in the selected application slots")
    return [{"name": name, "subtype": subtype, "offset": offset, "size": size}
            for name, subtype, offset, size in slots]


def run(repo, *command):
    return subprocess.check_output(command, cwd=repo, stderr=subprocess.PIPE)


def sdk_pin(repo, source, sdk_path="freeink-sdk"):
    require(COMMIT.fullmatch(source), "expected an exact source commit")
    require(run(repo, "git", "rev-parse", "HEAD").decode().strip() == source, "source checkout mismatch")
    row = run(repo, "git", "ls-tree", source, sdk_path).decode().split()
    require(len(row) == 4 and row[:2] == ["160000", "commit"] and COMMIT.fullmatch(row[2]),
            "missing FreeInk SDK gitlink")
    return row[2]


def verify_checkout(repo, source, sdk_path="freeink-sdk"):
    pin = sdk_pin(repo, source, sdk_path)
    require(run(repo / sdk_path, "git", "rev-parse", "HEAD").decode().strip() == pin, "SDK pin mismatch")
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
    toolchain = "toolchain-riscv32-esp" if device.elf_machine == 243 else "toolchain-xtensa-esp-elf"
    require({"espressif32", toolchain, "framework-arduinoespressif32",
             "framework-arduinoespressif32-libs"} <= names, "resolved platform/toolchain inventory incomplete")
    core_version = re.fullmatch(r"PlatformIO Core, version ([0-9]+(?:\.[0-9]+){2}[\w.+-]*)",
                                run(repo, "pio", "--version").decode().strip())
    require(core_version and core_version[1] == device.core_version,
            f"unexpected PlatformIO Core version; {env} requires {device.core_version}")
    effective = run(repo, "pio", "project", "config", "--json-output")
    env_config = dict(dict(json.loads(effective))[f"env:{env}"])
    if device.name == "metalio-eink4-plus":
        require(env_config.get("board_build.partitions") == device.partition_file,
                "effective Metalio partition profile differs from source")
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


def verify_boot_app0(data, device):
    require(len(data) == device.boot_app0_size, "Metalio boot_app0.bin has the wrong size")
    sequence = data[:4]
    state, crc = struct.unpack_from("<II", data, 0x18)
    # A fresh install must select the newly written app0, never stale app1.
    # Arduino ships an invalid zero sequence in the otherwise erased second sector.
    second_sequence = data[0x1000:0x1004]
    require(sequence == struct.pack("<I", 1)
            and crc == zlib.crc32(sequence, 0xFFFFFFFF)
            and state in (0, 1, 2, 0xFFFFFFFF)
            and second_sequence in (b"\xff" * 4, b"\x00" * 4)
            and data[0x1004:] == b"\xff" * 0xFFC,
            "Metalio boot_app0.bin must select app0 with a valid OTA record and an empty second record")


def record(repo, env, source, binary, elf, partitions, bootloader, boot_app0=None):
    device = enabled_devices(repo, source)[env] if env == "metalio-eink4-plus" else DEVICES[env]
    pin = verify_checkout(repo, source, device.sdk_path)
    data = binary.read_bytes()
    elf_sha, sdk_project = parse_image(data, device)
    elf_data = elf.read_bytes()
    require(len(elf_data) >= 20 and elf_data[:6] == b"\x7fELF\x01\x01"
            and struct.unpack_from("<H", elf_data, 18)[0] == device.elf_machine, "wrong ELF architecture")
    require(digest(elf_data) == elf_sha, "binary does not match the supplied ELF")
    partition_bytes = partitions.read_bytes()
    slots = parse_partitions(partition_bytes, device, len(data))
    bootloader_bytes = bootloader.read_bytes()
    if device.bootloader_offset is not None:
        verify_bootloader(bootloader_bytes, data, device)
    require((boot_app0 is not None) == (device.boot_app0_size is not None),
            "Metalio requires boot_app0.bin; this companion is not used for other devices")
    boot_app0_info = {}
    if boot_app0 is not None:
        ota_bytes = boot_app0.read_bytes()
        verify_boot_app0(ota_bytes, device)
        boot_app0_info["boot_app0_sha256"] = digest(ota_bytes)
    return {
        **boot_app0_info,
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
        "bootloader_sha256": digest(bootloader_bytes),
        "app_partitions": slots,
        "build_inputs": collect_build_inputs(repo, env, device),
    }


def verify_bundle(directory, suffix, source, pins, devices=DEVICES, companion_suffix=None, package_inky=False):
    companion_suffix = companion_suffix or suffix
    require(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]*", companion_suffix), "invalid companion asset suffix")
    require(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]*", suffix), "invalid release asset suffix")
    def app_name(device):
        app_suffix = companion_suffix if device.bootloader_offset is not None else suffix
        return f"firmware-{device.name}-{app_suffix}.bin"

    expected_names = {app_name(device) for device in devices.values()}
    companion_names = {f"{kind}-{device.name}-{companion_suffix}.bin"
                       for device in devices.values() if device.bootloader_offset is not None
                       for kind in ("partitions", "bootloader")}
    companion_names.update(f"boot-app0-{device.name}-{companion_suffix}.bin"
                           for device in devices.values() if device.boot_app0_size is not None)
    require({p.name for p in directory.glob("*.bin")} == expected_names | companion_names,
            "incomplete or unexpected firmware asset set")
    require({p.name for p in directory.glob("*.bin.provenance.json")}
            == {f"{name}.provenance.json" for name in expected_names}, "incomplete or unexpected provenance set")
    inky_images = {}
    if package_inky:
        require(not any(directory.glob("metalio-eink4-plus-inky-asset-*.zip")), "unexpected existing Inky archive")
    for env, device in devices.items():
        name = app_name(device)
        info = json.loads((directory / f"{name}.provenance.json").read_text())
        data = (directory / name).read_bytes()
        elf_sha, sdk_project = parse_image(data, device)
        expected = {
            "schema": 1, "source_commit": source, "freeink_sdk_commit": pins[device.sdk_path], "environment": env,
            "device": device.name, "board": device.board, "chip": device.chip, "chip_id": device.chip_id,
            "firmware": name, "firmware_size": len(data), "firmware_sha256": digest(data), "elf_sha256": elf_sha,
            "sdk_project": sdk_project,
        }
        require(all(info.get(k) == v for k, v in expected.items()), f"provenance mismatch: {name}")
        slots, _ = partition_layout(device)
        expected_slots = [{"name": n, "subtype": t, "offset": o, "size": s} for n, t, o, s in slots]
        require(info.get("app_partitions") == expected_slots, f"unexpected provenance partition layout: {name}")
        require(len(data) <= min(s for _, t, _, s in slots if t >= 0x10), f"firmware oversized: {name}")
        for key in ("partition_sha256", "bootloader_sha256"):
            require(isinstance(info.get(key), str) and SHA256.fullmatch(info[key]), f"{key} missing: {name}")
        if device.bootloader_offset is not None:
            partitions = (directory / f"partitions-{device.name}-{companion_suffix}.bin").read_bytes()
            bootloader = (directory / f"bootloader-{device.name}-{companion_suffix}.bin").read_bytes()
            require(info["partition_sha256"] == digest(partitions) and info["bootloader_sha256"] == digest(bootloader),
                    f"companion image provenance mismatch: {name}")
            require(parse_partitions(partitions, device, len(data)) == expected_slots,
                    f"companion image partition layout mismatch: {name}")
            verify_bootloader(bootloader, data, device)
        if device.boot_app0_size is not None:
            ota_bytes = (directory / f"boot-app0-{device.name}-{companion_suffix}.bin").read_bytes()
            verify_boot_app0(ota_bytes, device)
            require(info.get("boot_app0_sha256") == digest(ota_bytes),
                    f"boot_app0 companion provenance mismatch: {name}")
        require(isinstance(info.get("build_inputs"), dict) and info["build_inputs"], f"build inputs missing: {name}")
        if package_inky and env == "metalio-eink4-plus":
            # Package the exact bytes just checked, not a second read of the
            # potentially different companion files.
            inky_images = {
                name: data,
                f"bootloader-{device.name}-{companion_suffix}.bin": bootloader,
                f"partitions-{device.name}-{companion_suffix}.bin": partitions,
                f"boot-app0-{device.name}-{companion_suffix}.bin": ota_bytes,
            }
            require(not any((directory / filename).is_symlink() for filename in inky_images),
                    "Inky archive inputs must be regular asset files")
    if inky_images:
        archive = directory / f"metalio-eink4-plus-inky-asset-{companion_suffix}.zip"
        # All device verification must succeed before creating the archive.
        # Stored entries, fixed times and permissions make reproducible bytes.
        with zipfile.ZipFile(archive, mode="x", compression=zipfile.ZIP_STORED) as output:
            for filename, image in inky_images.items():
                entry = zipfile.ZipInfo(filename)
                entry.create_system = 3
                entry.external_attr = 0o100644 << 16
                output.writestr(entry, image)
        print(f"Packaged verified Metalio first-install images: {archive.name}")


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
            args.add_argument("--boot-app0", type=Path)
        else:
            args.add_argument("--directory", required=True, type=Path)
            args.add_argument("--suffix", required=True)
            args.add_argument("--companion-suffix")
            args.add_argument("--package-inky", action="store_true", help="package verified Metalio images for Inky")
    args = parser.parse_args()
    try:
        if args.command == "record":
            info = record(args.repo, args.environment, args.source, args.binary, args.elf, args.partitions, args.bootloader,
                          args.boot_app0)
            sidecar = args.binary.with_name(f"{args.binary.name}.provenance.json")
            sidecar.write_text(json.dumps(info, indent=2, sort_keys=True) + "\n")
            print(f"Verified application image, ELF, board, and partition layout: {args.binary.name}")
        else:
            devices = enabled_devices(args.repo, args.source)
            pins = {path: sdk_pin(args.repo, args.source, path) for path in {d.sdk_path for d in devices.values()}}
            verify_bundle(args.directory, args.suffix, args.source, pins, devices, args.companion_suffix,
                          args.package_inky)
            print(f"Verified all {len(devices)} firmware artifacts for {args.source}")
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        # Do not print failed command output; it may include effective config.
        print(f"Firmware release verification failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
