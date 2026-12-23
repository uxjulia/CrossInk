"""Bench check tests. No physical board, serial port, or network is used."""
from collections import deque
from pathlib import Path
from types import SimpleNamespace
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import MagicMock, patch
import zlib

from test_verify_release_firmware import make_image, make_partitions
import run_firmware_bench as b


def selector(*entries):
    data = bytearray(b"\xff" * 0x2000)
    for i, (seq, state, good_crc) in enumerate(entries):
        raw = struct.pack("<I", seq)
        crc = zlib.crc32(raw, 0xFFFFFFFF)
        struct.pack_into("<I20xII", data, 0x1000 * i, seq, state, crc ^ (not good_crc))
    return bytes(data)


class FakeSerial:
    def __init__(self, *data):
        self.data = deque(data)

    def read(self, _size):
        return self.data.popleft() if self.data else b""


class BenchTests(unittest.TestCase):
    def test_stock_targets(self):
        for profile, (env, chip, _) in b.PROFILES.items():
            dev = b.DEVICES[env]
            self.assertEqual(dev.chip, chip)
            with self.subTest(profile=profile), tempfile.TemporaryDirectory() as tmp:
                a = Path(tmp) / "candidate.bin"
                z = Path(tmp) / "recovery.bin"
                a.write_bytes(make_image(dev, elf=b"candidate"))
                z.write_bytes(make_image(dev, elf=b"recovery"))
                command = [sys.executable, b.__file__, "--device", profile,
                           "--candidate", str(a), "--candidate-sha", b.digest(a.read_bytes()),
                           "--recovery", str(z), "--recovery-sha", b.digest(z.read_bytes())]
                # Neither executable exists: the default must never touch hardware.
                r = subprocess.run(command + ["--esptool", "/nonexistent", "--openocd", "/nonexistent"],
                                   text=True, capture_output=True)
                self.assertEqual(r.returncode, 0, r.stderr)
                self.assertIn('"preflight_only"', r.stdout)
                r = subprocess.run(command + ["--run"], text=True, capture_output=True)
                self.assertNotEqual(r.returncode, 0)
                self.assertIn("bench --mac", r.stderr)

    def test_overclock_and_ambiguous_source(self):
        for device in b.PROFILES:
            header = bytes([0xE9, 1, 2, 0x4F])
            self.assertEqual(b.check_clock([2, 0x10001, 0x10001], device, header)["spi1_mhz"], 80)
            self.assertEqual(b.check_clock([0, 0x80000000, 0x80000000], device, header)["spi1_mhz"], 80)
            with self.assertRaisesRegex(ValueError, "SPI1=160"):
                b.check_clock([2, 0x10001, 0x80000000], device, header)
            with self.assertRaisesRegex(ValueError, "ambiguous"):
                b.check_clock([1, 0, 0], device, header)

    def test_slot_selection(self):
        self.assertEqual(b.select_slot(selector((1, 2, True), (2, 2, True))), (1, 2))
        self.assertEqual(b.select_slot(selector((1, 2, True), (2, 4, True))), (0, 1))
        self.assertEqual(b.select_slot(selector((1, 2, True), (2, 2, False))), (0, 1))
        for bad in [selector(), selector((2, 1, True)), selector((2, 2, True), (2, 2, True))]:
            with self.assertRaises(ValueError):
                b.select_slot(bad)

    def test_readback_verifies_slot_and_sha(self):
        dev = b.DEVICES["x4-pro"]
        image = make_image(dev)
        state = selector((1, 2, True), (2, 2, True))
        table = make_partitions(dev)
        with patch.object(b, "esptool_read", side_effect=[table, state, image, state]) as read:
            self.assertEqual(b.verify_selected_image(None, "esp32s3", dev,
                                                     {"bytes": len(image), "sha256": b.digest(image)}), (1, 2))
            self.assertEqual(read.call_args_list[2].args[2], 0x650000)
        with patch.object(b, "esptool_read", side_effect=[table, state, image[::-1]]):
            with self.assertRaisesRegex(ValueError, "bytes do not match"):
                b.verify_selected_image(None, "esp32s3", dev, {"bytes": len(image), "sha256": b.digest(image)})

    def test_jtag_requires_live_clock_and_matching_running_elf(self):
        args = SimpleNamespace(openocd="openocd", openocd_scripts=None, mac="aa:bb:cc:dd:ee:ff")
        expected = {"descriptor": 0x3C000020, "elf": "12345678" * 8, "header": bytes([0xe9, 1, 2, 0x4f])}
        trace = ("esp_usb_jtag: serial (AA:BB:CC:DD:EE:FF)\n"
                 "BENCH_CLOCK 0x2 0x10001 0x10001\nBENCH_ELF " + "0x78563412 " * 8 + "\n")
        with patch.object(b.subprocess, "run", return_value=SimpleNamespace(returncode=0, stdout=trace, stderr="")) as run:
            self.assertEqual(b.live_probe(args, "x4-pro", 0x600030EC, expected)["spi1_mhz"], 80)
            cmd = " ".join(run.call_args.args[0])
            for token in ("ESP_FLASH_SIZE 0", "adapter serial AA:BB:CC:DD:EE:FF", "resume", "0x600030ec"):
                self.assertIn(token, cmd)
            with self.assertRaisesRegex(ValueError, "fingerprint"):
                b.live_probe(args, "x3", 0x600030E0, dict(expected, elf="ff" * 32))

    def test_fresh_ordered_serial_success(self):
        stream = FakeSerial(b"[WIFI] WiFi scan usable networks=5\n[WIFI] Starting ",
                            b"WiFi scan\n[WIFI] WiFi scan usable networks=3\r\n")
        b.await_log(stream, b.SCAN_START, b.SCAN_OK, 1)
        b.await_log(FakeSerial(b"[FW] SD update: test.bin\n[FW] SD firmware update complete, restarting\n"),
                    b.UPDATE_START, b.UPDATE_OK, 1)

    def test_update_must_observe_healthy_first_boot(self):
        markers = b.SD_UPDATE_STAGES
        update = b"[FW] SD update: test.bin\n[FW] SD firmware update complete, restarting\n"
        reboot = b"[BOOT] Reset diagnostic: reset=3(SW) sleepWake=0(UNDEFINED)\n"
        home = b"[BOOT] Post-GPIO diagnostic: device=X4 Pro\n[MEM] Periodic: heap free=1000\n"
        b.await_stages(FakeSerial(update + reboot + home), markers, 1)
        for reset in (b"[BOOT] Reset diagnostic: reset=7(WDT)\n",
                      b"[BOOT] Reset diagnostic: reset=1(POWERON)\n",
                      b"[BOOT] Reset diagnostic: reset=6(TASK_WDT)\n", reboot):
            with self.assertRaises(ValueError):
                b.await_stages(FakeSerial(update + reset + reboot + home), markers, 1)
        with patch.object(b.time, "monotonic", side_effect=iter([0, 0, 2])):
            with self.assertRaisesRegex(ValueError, "stage 3"):
                b.await_stages(FakeSerial(update), markers, 1)

    def test_guided_pass_requires_other_slot_and_unchanged_bootloader(self):
        args = SimpleNamespace(port="/fake", mac="aa:bb:cc:dd:ee:ff", clock_registers=None,
                               sd_copy=Path("spare.bin"), device="x4-pro", timeout=1)
        good = {"sha256": "a" * 64, "name": "known-good.bin"}
        candidate = {"sha256": "b" * 64}
        clock = {"spi1_mhz": 80}
        baseline, active, updated = (0, 1), (0, 1), (1, 2)
        first = selector((1, 2, True))
        last = selector((1, 2, True), (2, 2, True))
        dev = b.DEVICES["x4-pro"]
        serial = SimpleNamespace(Serial=MagicMock())
        port = serial.Serial.return_value.__enter__.return_value
        port.in_waiting = 0
        port.read.return_value = b""
        for new_slot, match in ((updated, None), ((0, 3), "other slot")):
            with (patch.dict(sys.modules, {"serial": serial}), patch.object(b.sys.stdin, "isatty", return_value=True),
                  patch.object(b, "package", return_value=good), patch.object(b, "confirm"),
                  patch("builtins.input", return_value=""), patch("builtins.print"),
                  patch.object(b, "await_log"), patch.object(b, "await_stages", return_value=b"") as update_monitor,
                  patch.object(b, "live_probe", return_value=clock),
                  patch.object(b, "verify_selected_image", side_effect=[baseline, active, new_slot]),
                  patch.object(b, "esptool_read", side_effect=[b"L", b"L", first, b"L", last])):
                if match:
                    with self.assertRaisesRegex(ValueError, match):
                        b.guided_run(args, "esp32s3", 0x600030EC, dev, candidate, good)
                else:
                    result = b.guided_run(args, "esp32s3", 0x600030EC, dev, candidate, good)
                    self.assertEqual(result["sd_update"]["to_slot"], 1)
                    self.assertEqual(result["bootloader_sha256"], b.digest(b"L"))
                    self.assertEqual(update_monitor.call_args.args[1], b.SD_UPDATE_STAGES)

    def test_serial_bad_chip_and_installed_header(self):
        for bad in ("[FW] image validation failed: BAD_CHIP", "[FLASH] Installed header unreadable; target chip=0x0009",
                    "E spi_flash: restore cache fail", "[FLASH] Flash readback did not match the validated image"):
            with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, "device logged"):
                b.await_log(FakeSerial((bad + "\n").encode()), b.UPDATE_START, b.UPDATE_OK, 1)

    def test_failed_or_empty_scan_cannot_pass(self):
        with patch.object(b.time, "monotonic", side_effect=iter([0, 0, 2])):
            with self.assertRaisesRegex(ValueError, "timed out"):
                b.await_log(FakeSerial(b"[WIFI] Starting WiFi scan\n[WIFI] WiFi scan usable networks=0\n"),
                            b.SCAN_START, b.SCAN_OK, 1)


if __name__ == "__main__":
    unittest.main()
