#!/usr/bin/env python3
"""Run PlatformIO Cppcheck with the analyzer version used by CI."""

from functools import cache
from pathlib import Path
import sys

from platformio.__main__ import main as platformio_main
from platformio.check.tools.cppcheck import CppcheckCheckTool
from platformio.package.manager.tool import ToolPackageManager


@cache
def cppcheck_path():
    # Resolve the pinned analyzer after PlatformIO prepares build metadata.
    # The framework may install a newer analyzer while generating that metadata.
    package = ToolPackageManager().install("platformio/tool-cppcheck@~1.21100.0")
    return str(Path(package.path) / "cppcheck")


def main():
    configure_command = CppcheckCheckTool.configure_command

    def use_pinned_cppcheck(self, language, src_file):
        command = configure_command(self, language, src_file)
        command[0] = cppcheck_path()
        return command

    CppcheckCheckTool.configure_command = use_pinned_cppcheck
    return platformio_main([sys.argv[0], "check", *sys.argv[1:]])


if __name__ == "__main__":
    sys.exit(main())
