from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "lib/EpdFont/scripts"))
import fontconvert_sdcard as converter


class CjkEnclosedPresetTest(unittest.TestCase):
    def test_enclosed_range_and_existing_cjk_coverage(self):
        intervals = converter.resolve_intervals("cjk")
        for codepoint in (*range(0x3200, 0x3300), ord("あ"), ord("漢"), ord("Ａ")):
            with self.subTest(codepoint=codepoint):
                self.assertTrue(converter.code_point_in_intervals(codepoint, intervals))

    def test_unrelated_presets_do_not_gain_enclosed_cjk(self):
        for preset in ("ascii", "reading", "builtin"):
            with self.subTest(preset=preset):
                self.assertFalse(converter.code_point_in_intervals(0x3231, converter.resolve_intervals(preset)))


if __name__ == "__main__":
    unittest.main()
