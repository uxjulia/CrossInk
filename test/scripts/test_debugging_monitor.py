"""Run with python3 -m unittest discover -s test/scripts (monitor dependencies required)."""
import io
import os
import sys
import unittest
from collections import deque
from pathlib import Path
from unittest import mock

os.environ.setdefault("MPLBACKEND", "Agg")
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import debugging_monitor as monitor


class MemoryLogsTest(unittest.TestCase):
    def test_crossink_combined_pools(self):
        line = "[MEM] Periodic: heap free=85000 total=270000 min=30000 maxAlloc=49000 psram free=7000000 total=8388608 min=6000000 maxAlloc=6500000"
        self.assertEqual(monitor.parse_memory_samples(line), [
            ("heap", (85000, 270000, 49000)),
            ("psram", (7000000, 8388608, 6500000)),
        ])

    def test_c3_heap_only(self):
        self.assertEqual(monitor.parse_memory_samples("[MEM] Boot: heap free=1 total=2 min=0 maxAlloc=1"),
                         [("heap", (1, 2, 1))])

    def test_legacy_separate_lines(self):
        stats = "Free: 100 bytes, Total: 200 bytes, Min Free: 50 bytes, MaxAlloc: 80 bytes"
        self.assertEqual(monitor.parse_memory_samples("[MEM] " + stats), [("heap", (100, 200, 80))])
        self.assertEqual(monitor.parse_memory_samples("[MEM] PSRAM: " + stats), [("psram", (100, 200, 80))])

    def test_missing_values_do_not_become_zero(self):
        self.assertEqual(monitor.parse_memory_samples("[MEM] no statistics"), [("heap", (None, None, None))])

    def test_psram_creates_separate_subplot(self):
        monitor.shutdown_event.clear()
        for data in (monitor.time_data, monitor.free_mem_data, monitor.total_mem_data, monitor.max_alloc_data,
                     monitor.psram_time_data, monitor.psram_free_mem_data, monitor.psram_total_mem_data,
                     monitor.psram_max_alloc_data):
            data.clear()
        monitor.time_data.append("12:00:00")
        monitor.free_mem_data.append(85)
        monitor.total_mem_data.append(270)
        monitor.max_alloc_data.append(49)
        monitor.update_graph(0)
        self.assertEqual(len(monitor.plt.gcf().axes), 1)
        monitor.psram_time_data.append("12:00:00")
        monitor.psram_free_mem_data.append(7000)
        monitor.psram_total_mem_data.append(8192)
        monitor.psram_max_alloc_data.append(6500)
        monitor.update_graph(1)
        self.assertEqual(len(monitor.plt.gcf().axes), 2)
        monitor.plt.close("all")


class ScreenshotSerial:
    """Short reads and timeouts without sleeping or needing a USB device."""

    baudrate = 115200

    def __init__(self, *chunks):
        self.chunks = deque(chunks)
        self.elapsed = 0.0

    def read(self, size):
        chunk = self.chunks.popleft() if self.chunks else b""
        self.elapsed += 0.1 if not chunk else max(0.001, len(chunk[:size]) * 10 / self.baudrate)
        if len(chunk) > size:
            self.chunks.appendleft(chunk[size:])
        return chunk[:size]


class ScreenshotFramesTest(unittest.TestCase):
    def setUp(self):
        monitor.shutdown_event.clear()
        self.addCleanup(monitor.shutdown_event.clear)

    def read_frame(self, serial, size):
        with mock.patch.object(monitor.time, "monotonic", lambda: serial.elapsed):
            return monitor.read_screenshot_frame(serial, size)

    def test_full_frame_and_split_trailer(self):
        pixels = b"\x00\xff" * 24000
        for newline in (b"\n", b"\r\n"):
            with self.subTest(newline=newline):
                serial = ScreenshotSerial(pixels[:9728], b"", pixels[9728:], b"SCREEN", b"", b"SHOT_END", newline)
                self.assertEqual(self.read_frame(serial, len(pixels)), pixels)

    def test_short_frame_followed_by_old_success_marker_and_logs(self):
        pixels = b"\x00" * 9728
        logs = b"[INF] device is ready\n" * 3000
        serial = ScreenshotSerial(pixels, b"SCREENSHOT_END\n", logs)
        self.assertIsNone(self.read_frame(serial, 48000))

    def test_absent_trailer_times_out(self):
        serial = ScreenshotSerial(b"data")
        self.assertIsNone(self.read_frame(serial, 4))
        self.assertLess(serial.elapsed, 1.3)

    def test_trailer_requires_newline_and_cannot_be_found_in_later_logs(self):
        for trailer in (b"SCREENSHOT_END", b"[INF] log\nSCREENSHOT_END\n", b"SCREENSHOT_END_BOGUS\n"):
            with self.subTest(trailer=trailer):
                self.assertIsNone(self.read_frame(ScreenshotSerial(b"data", trailer), 4))

    def test_incomplete_payload_times_out_even_with_continuous_progress(self):
        serial = ScreenshotSerial(*([b"\x00", b""] * 200))
        self.assertIsNone(self.read_frame(serial, 1000))
        self.assertAlmostEqual(serial.elapsed, 10.1, delta=0.15)
        self.assertTrue(serial.chunks)

    def test_slow_baud_gets_time_for_frame(self):
        serial = ScreenshotSerial(*([b"\x00" * 400] * 120), b"SCREENSHOT_END\n")
        serial.baudrate = 9600
        self.assertEqual(self.read_frame(serial, 48000), b"\x00" * 48000)

    def test_worker_only_saves_completed_capture_and_returns_to_logs(self):
        serial = ScreenshotSerial(b"bad!X", b"good", b"SCREENSHOT_END\n")
        serial.readline = mock.Mock(side_effect=[
            b"SCREENSHOT_START:4\n",
            b"SCREENSHOT_START:4\n",
            b"[00001] back to logs\n",
            OSError("port disconnected"),
        ])
        with (
            mock.patch.object(monitor, "Image", None),
            mock.patch.object(monitor.time, "monotonic", lambda: serial.elapsed),
            mock.patch("builtins.open", mock.mock_open()) as output,
            mock.patch("builtins.print") as printer,
        ):
            monitor.serial_worker(serial, {})
        output.assert_called_once_with("screenshot.raw", "wb")
        output().write.assert_called_once_with(b"good")
        self.assertTrue(any("back to logs" in str(call) for call in printer.call_args_list))



class ScreenshotGeometryTest(unittest.TestCase):
    def test_legacy_x3_x4_and_unknown_sizes(self):
        self.assertEqual(monitor.parse_screenshot_header("SCREENSHOT_START:52272"), (52272, (792, 528, 99)))
        self.assertEqual(monitor.parse_screenshot_header("SCREENSHOT_START:48000"), (48000, (800, 480, 100)))
        self.assertEqual(monitor.parse_screenshot_header("SCREENSHOT_START:42"), (42, None))

    def test_explicit_geometry_wins_even_with_the_same_byte_count(self):
        for header, geometry in [
            ("SCREENSHOT_START:52272:792:528:99", (792, 528, 99)),
            ("SCREENSHOT_START:52272:528:792:66", (528, 792, 66)),
        ]:
            with self.subTest(header=header):
                self.assertEqual(monitor.parse_screenshot_header(header), (52272, geometry))

    def test_invalid_geometry_rejected(self):
        for header in [
            "48000:792:528:99",
            "52272:792:528",
            "528:792:528:1",
            "1:0:1:1",
            "1:4097:1:1",
            "2097153",
            "bad",
            "0",
        ]:
            with self.subTest(header=header), self.assertRaises(ValueError):
                monitor.parse_screenshot_header("SCREENSHOT_START:" + header)

    @unittest.skipIf(monitor.Image is None, "Pillow is required for bitmap decoding")
    def test_saved_bitmaps_preserve_orientation_and_padded_rows(self):
        # Different bits in different rows catch transposes, mirrored images
        # and accidental use of the old 100-byte row stride on the X3.
        for width, height, stride in ((792, 528, 99), (800, 480, 100), (13, 4, 4), (9, 13, 2)):
            with self.subTest(geometry=(width, height, stride)):
                pixels = bytearray(height * stride)
                points = ((2, 1), (width - 2, height - 2))
                for x, y in points:
                    pixels[y * stride + x // 8] |= 0x80 >> (x % 8)
                bmp = io.BytesIO()
                original_save = monitor.Image.Image.save

                def save(image, path):
                    self.assertEqual(path, "screenshot.bmp")
                    original_save(image, bmp, format="BMP")

                with mock.patch.object(monitor.Image.Image, "save", save), mock.patch("builtins.print"):
                    monitor.save_screenshot(pixels, (width, height, stride))
                with monitor.Image.open(bmp) as image:
                    portrait = width > height
                    self.assertEqual(image.size, (height, width) if portrait else (width, height))
                    for x, y in points:
                        self.assertEqual(image.getpixel((height - 1 - y, x) if portrait else (x, y)), 255)
                    self.assertEqual(image.getpixel((0, 0)), 0)
