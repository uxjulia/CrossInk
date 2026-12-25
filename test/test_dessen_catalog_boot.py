"""Catalog apps use a one-shot, full-resource restart instead of a reduced boot."""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1] / "src"
MAIN = (ROOT / "main.cpp").read_text(encoding="utf-8")
CATALOG = (ROOT / "activities/plugins/PluginCatalogActivity.cpp").read_text(encoding="utf-8")


class DessenCatalogBootTests(unittest.TestCase):
    def test_picker_uses_explicit_restart(self):
        self.assertIn("silentRestartToDessenApp(plugin.appPath)", CATALOG)
        self.assertNotIn("makeUniqueNoThrow<DessenAppActivity>", CATALOG)

    def test_destination_restores_normal_resources(self):
        self.assertIn("static_assert(!isNetworkBootTargetValue(SILENT_REBOOT_TARGET_DESSEN))", MAIN)
        self.assertIn("const bool isNetworkResume = isNetworkBootTargetValue(snapshotTarget)", MAIN)

    def test_path_consumed_before_launch_and_revalidated(self):
        copied = MAIN.index("memcpy(snapshotDessenPath, silentDessenAppPath")
        cleared = MAIN.index("silentDessenAppPath[0] = '\\0';", copied)
        launch = MAIN.index("isInstalledDessenApp(snapshotDessenPath, false)")
        self.assertLess(copied, cleared)
        self.assertLess(cleared, launch)
        self.assertIn("SETTINGS.pluginsEnabled && isInstalledDessenApp(snapshotDessenPath, false)", MAIN)


if __name__ == "__main__":
    unittest.main()
