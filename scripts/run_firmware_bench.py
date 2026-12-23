#!/usr/bin/env python3
"""Operator-guided firmware release bench. Never issues a flash write over USB."""
import argparse
from fractions import Fraction
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
import time
import zlib

from verify_release_firmware import DEVICES, digest, parse_image, parse_partitions, require

PROFILES = {"x4-pro": ("x4-pro", "esp32s3", 0x600030EC),
            "x3": ("default", "esp32c3", 0x600030E0),
            "x4": ("default", "esp32c3", 0x600030E0)}
BAD_LOG = re.compile(
    r"Installed header (?:unreadable|magic=)|BAD_CHIP|restore cache fail|ESP_ERR_NVS_INVALID_STATE|"
    r"Failed to set station mode|WiFi scan did not start|WiFi scan failed|"
    r"flash failed:|image validation failed:|readback did not match|Guru Meditation|\bpanic\b|"
    r"Reset diagnostic: reset=\d+\((?:[A-Z_]*WDT|BROWNOUT|CPU_LOCKUP|PWR_GLITCH)\)",
    re.I,
)
SCAN_START = r"\[WIFI\] Starting WiFi scan"
SCAN_OK = r"\[WIFI\] WiFi scan usable networks=[1-9]\d*"
UPDATE_START = r"\[FW\] SD update:"
UPDATE_OK = r"\[FW\] SD firmware update complete, restarting"
RESTART = r"\[BOOT\] Reset diagnostic: reset=\d+\(SW\)"
BOOT_READY = r"\[BOOT\] Post-GPIO diagnostic:"
LOOP_READY = r"\[MEM\] Periodic: heap free="
SD_UPDATE_STAGES = (UPDATE_START, UPDATE_OK, RESTART, BOOT_READY, LOOP_READY)


def package(path, sha, device):
    require(re.fullmatch(r"[0-9a-fA-F]{64}", sha), "supply the complete published SHA-256")
    require(path.is_file() and 0 < path.stat().st_size <= 0x640000, "not a fitting app-only BIN")
    data = path.read_bytes()
    require(digest(data) == sha.lower(), f"published SHA-256 mismatch: {path.name}")
    elf_sha, sdk = parse_image(data, device)
    return {"name": path.name, "sha256": digest(data), "bytes": len(data), "elf": elf_sha, "sdk": sdk,
            "header": data[:24], "descriptor": struct.unpack_from("<I", data, 24)[0]}


def select_slot(raw):
    require(len(raw) == 0x2000, "invalid OTA selector size")
    live = []
    for start in (0, 0x1000):
        seq, = struct.unpack_from("<I", raw, start)
        state, crc = struct.unpack_from("<II", raw, start + 24)
        if seq in (0, 0xFFFFFFFF) or zlib.crc32(raw[start:start + 4], 0xFFFFFFFF) != crc:
            continue
        if state in (3, 4):
            continue
        live.append((seq, state))
    require(live and sum(s == max(live)[0] for s, _ in live) == 1, "no unique verified OTA selector")
    seq, state = max(live)
    require(state in (2, 0xFFFFFFFF), "selected OTA slot is not confirmed; do not proceed")
    return (seq - 1) % 2, seq


def clock_rates(core_select, spi0, spi1, profile):
    # 0/2 are unambiguous across the supported PLL sources. Intentionally
    # reject 1 (80/120) and 3 rather than inventing a measured frequency.
    selector = core_select & 3
    require(selector in (0, 2), f"{profile}: ambiguous or unsupported MSPI core clock selector {selector}")
    source = {0: 80, 2: 160}[selector]

    def rate(reg):
        divisor = 1 if reg & (1 << 31) else ((reg >> 16) & 255) + 1
        return Fraction(source, divisor)

    return rate(spi0), rate(spi1)


def check_clock(registers, profile, header):
    spi0, spi1 = clock_rates(*registers, profile)
    cap = {0xF: 80, 0: 40, 1: 26.667, 2: 20}.get(header[3] & 0xF)
    require(cap is not None, "image does not declare a supported flash frequency")
    require(spi0 <= cap and spi1 <= cap,
            f"flash clock over image limit: SPI0={float(spi0):g}, SPI1={float(spi1):g}, limit={cap:g} MHz")
    return {"spi0_mhz": float(spi0), "spi1_mhz": float(spi1), "image_limit_mhz": cap}


def esptool_read(args, chip, address, size):
    # No NVS, coredump, or full dumps. Do not echo serial output with MACs.
    with tempfile.TemporaryDirectory(prefix="crossink-bench-") as scratch:
        out = Path(scratch) / "flash-read.bin"
        run = subprocess.run(
            [args.esptool, "--chip", chip, "--port", args.port, "--baud", "460800",
             "read-flash", hex(address), hex(size), str(out)], capture_output=True, text=True, timeout=90,
        )
        require(run.returncode == 0 and out.is_file(), "USB read failed; verify port and supported read access")
        macs = re.findall(r"(?im)^(?:Base )?MAC:\s*([0-9a-f:]{17})\s*$", run.stdout)
        require(len(set(m.lower() for m in macs)) == 1 and macs[0].lower() == args.mac.lower(),
                "connected device identity differs from the authorized bench unit")
        result = out.read_bytes()
        require(len(result) == size, "short USB read")
        return result


def verify_selected_image(args, chip, device, expected):
    layout = parse_partitions(esptool_read(args, chip, 0x8000, 0xC00), device, expected["bytes"])
    before = select_slot(esptool_read(args, chip, 0xE000, 0x2000))
    slot = layout[before[0]]
    raw = esptool_read(args, chip, slot["offset"], expected["bytes"])
    require(digest(raw) == expected["sha256"], f"{slot['name']} bytes do not match the expected BIN")
    require(select_slot(esptool_read(args, chip, 0xE000, 0x2000)) == before,
            "OTA slot selection changed during readback")
    return before


def await_stages(port, patterns, seconds):
    deadline = time.monotonic() + seconds
    stage = 0
    remainder = b""
    while time.monotonic() < deadline:
        remainder += port.read(4096)
        lines = remainder.split(b"\n")
        remainder = lines.pop()
        require(len(remainder) <= 65536, "serial log contains an invalid oversized line")
        for line in lines:
            line = line.decode("utf-8", errors="replace")
            failure = BAD_LOG.search(line)
            require(failure is None, f"device logged a bench failure: {failure.group(0) if failure else ''}")
            if patterns == SD_UPDATE_STAGES and stage >= 2 and "[BOOT] Reset diagnostic:" in line:
                require(stage == 2 and re.search(RESTART, line),
                        "unexpected reset before the replacement reached its normal loop")
            if stage < len(patterns) and re.search(patterns[stage], line):
                stage += 1
        if stage == len(patterns):
            return remainder
    raise ValueError(f"timed out at log stage {stage + 1} of {len(patterns)}; missing evidence is not a pass")


def await_log(port, start, finish, seconds):
    await_stages(port, (start, finish), seconds)


def confirm(message, answer):
    require(input(f"{message}\nType {answer} to continue: ").strip() == answer, "operator cancelled")


def live_probe(args, profile, core, expected):
    board = "esp32s3-builtin.cfg" if profile == "x4-pro" else "esp32c3-builtin.cfg"
    base = ["-s", str(args.openocd_scripts)] if args.openocd_scripts else []
    # USB serial from Espressif's built-in JTAG is the base MAC. Pin it
    # before opening JTAG; never attach to the first available adapter.
    descriptor = expected["descriptor"]
    require(0x3C000000 <= descriptor <= 0x3DFFFFFF and descriptor % 4 == 0,
            "application descriptor is not at a supported mapped flash address")
    capture = (
        "init; halt; "
        f"set r [catch {{echo \"BENCH_CLOCK [read_memory {core:#x} 32 1] "
        "[read_memory 0x60003014 32 1] [read_memory 0x60002014 32 1]\"; "
        f"echo \"BENCH_ELF [read_memory {descriptor + 144:#x} 32 8]\"}} m]; "
        "resume; if {$r} {error $m}; shutdown"
    )
    result = subprocess.run(
        [args.openocd, *base, "-c", "bindto 127.0.0.1; set ESP_FLASH_SIZE 0; "
         "gdb port disabled; telnet port disabled; tcl port disabled",
         "-f", f"board/{board}", "-c", f"adapter serial {args.mac.upper()}; adapter speed 1000",
         "-c", capture], text=True, capture_output=True, timeout=30,
    )
    transcript = result.stdout + result.stderr
    captures = re.findall(r"BENCH_CLOCK (0x[0-9a-f]+) (0x[0-9a-f]+) (0x[0-9a-f]+)", transcript, re.I)
    expected_serial = f"serial ({args.mac.lower()})"
    require(result.returncode == 0 and expected_serial in transcript.lower() and len(captures) == 1,
            "JTAG clock capture failed or device identity was not verified; check that the reader is awake")
    fingerprints = re.findall(r"BENCH_ELF ((?:0x[0-9a-f]+ ?){8})", transcript, re.I)
    require(len(fingerprints) == 1, "could not read the running application's ELF fingerprint")
    elf = b"".join(struct.pack("<I", int(word, 16)) for word in fingerprints[0].split()).hex()
    require(elf == expected["elf"], "mapped running app fingerprint does not match expected BIN")
    return check_clock([int(x, 16) for x in captures[0]], profile, expected["header"])


def guided_run(args, chip, core, device, candidate, recovery):
    require(args.port and args.mac and re.fullmatch(r"(?:[0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}", args.mac),
            "--run requires --port and the known bench --mac")
    require(sys.stdin.isatty(), "guided hardware run needs an interactive terminal")
    require(args.clock_registers is None, "--run requires a fresh USB/JTAG clock capture, not supplied values")
    require(args.sd_copy and args.sd_copy.name.lower().endswith(".bin"),
            "--run requires --sd-copy, the known-good file on the mounted test card")
    sd = package(args.sd_copy, recovery["sha256"], device)
    try:
        import serial
    except ImportError as exc:
        raise ValueError("use a Python runtime with pyserial (such as the isolated bench virtualenv)") from exc
    require(hasattr(serial, "Serial"), "pyserial is required")
    print("USB reads below can reset the attached device; they never write flash.",
          flush=True)
    confirm("Safely eject the spare card. Start with the known-good firmware running on the bench reader.", "BASELINE")
    verify_selected_image(args, chip, device, recovery)
    loader = digest(esptool_read(args, chip, 0, 0x8000))
    confirm("Install the candidate app only over USB. Do not replace the bootloader or partition table. "
            "Insert the spare SD card and wait for Home.", "READ")
    before = verify_selected_image(args, chip, device, candidate)
    require(digest(esptool_read(args, chip, 0, 0x8000)) == loader,
            "bootloader changed during candidate preparation; do not proceed")
    confirm("Wait for the candidate to return to Home and leave it awake.", "CLOCK")
    clock = live_probe(args, args.device, core, candidate)
    # OpenOCD can suppress watchdogs when halting. Use a fresh normal boot
    # with the debugger detached for the measured Wi-Fi and SD phase.
    require(select_slot(esptool_read(args, chip, 0xE000, 0x2000)) == before,
            "candidate selector changed during post-JTAG reboot")
    # Serial is passive; the actual release BIN needs no debug-only commands.
    with serial.Serial(args.port, 115200, timeout=0.2) as port:
        input("Ready at Home? Press Enter here, then open Settings > System > Wi-Fi Networks on the device. ")
        port.reset_input_buffer()
        print("Waiting for a real scan with at least one usable network...", flush=True)
        await_log(port, SCAN_START, SCAN_OK, args.timeout)
        confirm("Verify the known test SSID is visible. Back out without saving credentials.", "NETWORK")
        port.reset_input_buffer()
        print(f"On the reader use SD Card Firmware Update, select {sd['name']}, "
              "and leave it at Update firmware? Do not confirm yet.", flush=True)
        input("Press Enter here when the confirmation prompt is visible. If it fails, cancel the run. ")
        print("Confirm the SD update on the reader now. Do not disconnect or reset during the write.", flush=True)
        tail = await_stages(port, SD_UPDATE_STAGES, args.timeout)
        confirm("Confirm the reader has restarted into a usable Home screen.", "BOOTED")
        waiting = port.in_waiting
        require(waiting <= 65536, "too much unreviewed serial output after the restart")
        tail += port.read(waiting)
        late = tail.decode("utf-8", errors="replace")
        require(not BAD_LOG.search(late) and "[BOOT] Reset diagnostic:" not in late,
                "unexpected diagnostic before Home confirmation")
    after = verify_selected_image(args, chip, device, recovery)
    require(digest(esptool_read(args, chip, 0, 0x8000)) == loader, "bootloader changed during SD update")
    require(after[0] != before[0] and after[1] > before[1], "SD update did not select the other slot")
    confirm("Wait for Home after the final USB read, and keep the reader awake.", "VERIFY")
    recovery_clock = live_probe(args, args.device, core, recovery)
    require(select_slot(esptool_read(args, chip, 0xE000, 0x2000)) == after,
            "recovery slot changed after the final debugger detach")
    return {"result": "pass", "clock": clock, "recovery_clock": recovery_clock, "bootloader_sha256": loader,
            "scan": "test SSID observed",
            "sd_update": {"from_slot": before[0], "to_slot": after[0], "verified_sha256": recovery["sha256"]}}


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--device", choices=PROFILES, required=True)
    for role in ("candidate", "recovery"):
        p.add_argument("--" + role, type=Path, required=True)
        p.add_argument("--" + role + "-sha", required=True)
    p.add_argument("--run", action="store_true", help="explicit opt-in to the guided physical test")
    p.add_argument("--port", help="explicit bench USB serial path; never auto-selected")
    p.add_argument("--mac", help="pre-recorded MAC of your unlocked bench unit")
    p.add_argument("--esptool", default="esptool", help="path to esptool 5.x")
    p.add_argument("--openocd", default="openocd", help="path to Espressif OpenOCD")
    p.add_argument("--openocd-scripts", type=Path, help="Espressif OpenOCD scripts directory")
    p.add_argument("--sd-copy", type=Path, help="the exact recovery BIN on the mounted spare card")
    p.add_argument("--clock-registers", metavar=("CORE", "SPI0", "SPI1"), nargs=3, type=lambda x: int(x, 0))
    p.add_argument("--timeout", type=int, default=150, help="seconds per serial activity (not USB reads)")
    p.add_argument("--report", type=Path, help="write a compact JSON receipt to a new file")
    args = p.parse_args(argv)
    env, chip, core_address = PROFILES[args.device]
    try:
        require(args.timeout > 0, "timeout must be positive")
        require(not args.report or not os.path.lexists(args.report), "report already exists; will not overwrite")
        device = DEVICES[env]
        candidate = package(args.candidate, args.candidate_sha, device)
        recovery = package(args.recovery, args.recovery_sha, device)
        require(candidate["sha256"] != recovery["sha256"], "use distinct candidate and known-good images")
        receipt = {"profile": args.device, "chip": chip, "core_clock_register": hex(core_address),
                   "candidate": {k: v for k, v in candidate.items() if k not in ("header", "descriptor")},
                   "recovery": {k: v for k, v in recovery.items() if k not in ("header", "descriptor")}}
        if args.run:
            receipt.update(guided_run(args, chip, core_address, device, candidate, recovery))
        else:
            receipt["result"] = "preflight_only"
            if args.clock_registers:
                receipt["clock"] = check_clock(args.clock_registers, args.device, candidate["header"])
        payload = json.dumps(receipt, indent=2)
        if args.report:
            with args.report.open("x") as out:
                out.write(payload + "\n")
        print(payload)
        return 0
    except (EOFError, KeyboardInterrupt, OSError, ValueError, subprocess.SubprocessError) as exc:
        print(f"Bench stopped (not a pass): {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
