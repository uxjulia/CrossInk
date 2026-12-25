"""Verify Metalio staging selects only the effective upload image at 0xe000."""

from pathlib import Path
from tempfile import TemporaryDirectory
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from stage_metalio_boot_app0 import stage_boot_app0


class FakeEnv(dict):
    def subst(self, value):
        return value.replace("$BUILD_DIR", self["build"]).replace("$FRAMEWORK", self["framework"])


class StageMetalioBootApp0Test(unittest.TestCase):
    def test_effective_upload_image_and_failures(self):
        with TemporaryDirectory() as temp:
            root = Path(temp)
            framework = root / "framework"
            framework.mkdir()
            image = framework / "boot_app0.bin"
            data = bytes(range(256)) * 32
            image.write_bytes(data)
            env = FakeEnv(build=str(root / "build"), framework=str(framework))
            intended = ("0xe000", "$FRAMEWORK/boot_app0.bin")
            env["FLASH_EXTRA_IMAGES"] = [("0x2000", "bootloader.bin"), intended]
            stage_boot_app0(env)
            self.assertEqual((root / "build" / "boot_app0.bin").read_bytes(), data)

            for invalid in ([], [("0x1000", intended[1])],
                            [intended, (0xE000, "other.bin")],
                            [("0xe000", "other.bin")]):
                with self.subTest(invalid=invalid), self.assertRaisesRegex(RuntimeError, "exactly one"):
                    env["FLASH_EXTRA_IMAGES"] = invalid
                    stage_boot_app0(env)

            env["FLASH_EXTRA_IMAGES"] = [(0xE000, intended[1])]
            image.write_bytes(data[:-1])
            with self.assertRaisesRegex(RuntimeError, "two OTA sectors"):
                stage_boot_app0(env)


if __name__ == "__main__":
    unittest.main()
