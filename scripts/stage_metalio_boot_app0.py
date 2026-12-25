"""Stage PlatformIO's effective Metalio OTA initializer without uploading."""

from pathlib import Path


def stage_boot_app0(env):
    ota_offset = 0xE000
    images = [
        Path(env.subst(str(image)))
        for offset, image in env.get("FLASH_EXTRA_IMAGES", [])
        if int(str(offset), 0) == ota_offset
    ]
    if len(images) != 1 or images[0].name != "boot_app0.bin":
        raise RuntimeError("Expected exactly one Arduino boot_app0.bin at OTA offset 0xe000")
    data = images[0].read_bytes()
    if len(data) != 0x2000:
        raise RuntimeError("Metalio boot_app0.bin must fill exactly two OTA sectors")
    output = Path(env.subst("$BUILD_DIR")) / "boot_app0.bin"
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(data)


def stage_target(target, source, env):
    stage_boot_app0(env)


if "Import" in globals():
    Import("env")  # Provided by PlatformIO.
    env.AddCustomTarget("release-boot-app0", None, stage_target,
                        title="Stage Metalio OTA initializer")
