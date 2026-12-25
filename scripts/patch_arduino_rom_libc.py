"""Use Espressif's cache-safe ROM libc in the final Arduino firmware link."""

from pathlib import Path


ROM_SCRIPTS = {
    "esp32c3": "esp32c3.rom.libc-suboptimal_for_misaligned_mem.ld",
    "esp32s3": "esp32s3.rom.libc.ld",
    "esp32s31": "esp32s31.rom.libc.ld",
}
C3_LIBC_ANCHORS = {
    f"esp_libc_include_{name}_impl"
    for name in ("memcpy", "memmove", "memcmp", "strcpy", "strncpy", "strncmp", "strcmp")
}


def configure_rom_libc(env):
    # PioArduino first builds the custom SDK with ESP-IDF, then links the
    # Arduino app using the prebuilt SDK's linker flags.
    if env.get("ARDUINO_LIB_COMPILE_FLAG") == "Build":
        return

    chip = env.BoardConfig().get("build.mcu")
    if chip not in ROM_SCRIPTS:
        raise RuntimeError(f"No cache-safe memcpy mapping configured for {chip}")

    sdk = Path(env.PioPlatform().get_package_dir("framework-arduinoespressif32-libs")) / chip
    rom_script = sdk / "ld" / ROM_SCRIPTS[chip]
    assertion = Path(env["PROJECT_DIR"]) / "scripts" / "check_cache_safe_memcpy.ld"
    flags = list(env["LINKFLAGS"])

    if chip == "esp32c3":
        config = (sdk / "sdkconfig").read_text(encoding="utf-8").splitlines()
        if "# CONFIG_LIBC_OPTIMIZED_MISALIGNED_ACCESS is not set" not in config:
            raise RuntimeError("ESP32-C3 SDK must be built with CONFIG_LIBC_OPTIMIZED_MISALIGNED_ACCESS=n")

        # The ROM configuration drops these objects from the rebuilt SDK.
        # Remove the matching -u pairs left over from the prebuilt SDK.
        flags = [
            flag for index, flag in enumerate(flags)
            if not (flag == "-u" and index + 1 < len(flags) and flags[index + 1] in C3_LIBC_ANCHORS)
            and not (flag in C3_LIBC_ANCHORS and index > 0 and flags[index - 1] == "-u")
        ]

    if not any(Path(str(flag)).name == rom_script.name for flag in flags):
        flags.extend(["-T", str(rom_script)])
    flags.extend(["-T", str(assertion)])
    env.Replace(LINKFLAGS=flags)
    env.Depends("$BUILD_DIR/${PROGNAME}.elf", [str(rom_script), str(assertion)])


Import("env")  # noqa: F821 -- provided by PlatformIO
configure_rom_libc(env)  # noqa: F821
