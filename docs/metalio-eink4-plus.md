---
title: Metalio E4 Plus
nav_order: 15.5
---

# Metalio E-Ink4 Plus

The Plus is an ESP32-S31 device. It is not the original Metalio E-Ink 4 or an
ESP32-S3 reader. Do not use another device's firmware, bootloader or partition
table on it.

## Local builds

Use PlatformIO Core 6.2.0 and initialize the nested submodules. These targets
use the S31 Arduino/ESP-IDF 6.1 toolchain and the same FreeInk SDK checkout
as the other CrossInk devices.

```sh
git submodule update --init --recursive
pio run -e metalio-eink4-plus
pio run -e metalio-eink4-plus-debug
```

Direct vector fonts and scalable built-in reader fonts offer 8–33 pt, in
1 pt steps. A new settings file defaults to 19 pt. This does not change
saved preferences or the sizes available in installed bitmap font packs.

The Plus uses native 12/15/18 pt Inter faces for the small, menu body, and
title UI font slots. Display → UI Scale still chooses Small (15 pt menu body)
or Large (18 pt). Menus, toolbars, keyboard controls, and status-bar spacing use
the matching display scale. Artwork and reader font sizes are not scaled by
this UI setting. Existing preferences and UI sizes on other devices are unchanged.

The default name is **CrossInk Metalio 4 Plus**. Nearby transfers use the short
name **Metalio 4 Plus** to fit the existing protocol; custom names still win.

## Flash layout

Metalio Plus uses the same partition layout as CrossPoint's expanded 16 MiB
layout: two 7.69 MiB application slots, at `0x10000` and `0x7c0000`, and
512 KiB of SPIFFS. This gives firmware more space while keeping NVS and OTA
metadata at the same addresses. Language and hyphenation packs use the existing
SD-cache/PSRAM fallback on the smaller data partition, as on Picco.

Existing early CrossInk test installations with 6.25 MiB slots must be
reinstalled once via USB using the matching four-image bundle to adopt the
new layout; an SD-card/OTA update only writes the app and will not migrate
partitions. Back up the full flash and SD card first. Reinstall any missing
language/hyphenation packs from the SD source packs after migration; do not
erase all flash or replace NVS. The compatible partition table alone does not
make another build's bootloader safe: the application and bootloader must
still use the same ESP-IDF build. Update Inky's Metalio companion assets and
layout verification alongside this change before public use.

## Buttons

Home uses its own **Controls → Home Button** settings. The two bezel page
keys use **Controls → Front Buttons**, independently of the volume keys.
Below **Orientation Aware**, the **Left** and **Right** sections each have
**Tap**, **Double Tap**, and **Long-Press** actions. Taps default to Previous
Page and Next Page, respectively. The physical **Side Shortcut** under
**Controls → Side Buttons** offers **Short-Press**, **Double-Press**, and
**Long-Press** while reading. All three double actions default to **Ignore**.
Menu navigation is unchanged, and Home and the touch Back control remain available.
**Orientation Aware** is an on/off toggle for the capacitive page keys. Enable it to configure
[Page Turn Directions](./controls.md#side-button-actions). The separate Home
key retains its own assignments.

## Haptics

Use **Settings → Controls → Haptics** to enable **Page Turns** and **On Touch**
independently. Both start off. **Strength** is **Low**, **Medium**, or **High**.
Page feedback covers screen and capacitive keys; mechanical keys and automatic
turns stay silent.

## Display

Interface text uses the panel's native gray refresh. High-depth custom BMPs
and EPUB JPEG/PNG covers use it on the full-screen sleep display when
Cover Filter is set to None.
Book pages keep the normal reader refresh, and Cover Overlay and filtered
sleep screens keep their existing rendering.

On hardware, compare Settings text and an unfiltered sleep cover before and
after the update, including entering and leaving Dark Mode. Check idle
background graying separately, without turning pages or changing the frontlight.

## Validation

The native environment is `metalio-eink4-plus-simulator`. Its Metalio board
profile is available in the published CrossInk Simulator main branch. The
desktop simulator can exercise navigation, fonts, and the 1216×684 layout. It cannot validate the
S31 panel driver, real touch controller, or USB switching.

S31 CPU boot and serial testing in CrossInk Emulator requires a version that
actually supports the `metalio-eink4-plus` target. The currently available
wrapper does not list it as a device. Even with a compatible emulator, the
Metalio panel and all board peripherals require physical testing.

Before distributing a build, use a maintainer unit with a verified recovery
path. Check boot from SD, touch and bezel keys, text and image refreshes,
frontlight, sleep/wake on and off USB, Wi-Fi, USB Drive, and A/B update and
rollback. Keep the bootloader and partition table paired with the app that was
built alongside them, especially for a full serial installation. The on-device updater rejects an app built for a different
ESP-IDF bootloader version; use the matching bundle in that case.

For first-time Metalio 4 Plus installs, use Inky. The firmware BIN alone is
for updates on an existing compatible CrossInk installation. Inky downloads
the Inky asset ZIP (`metalio-eink4-plus-inky-asset-<tag>.zip`) automatically
from the same official GitHub release.
It contains four same-suffix images. Inky validates the ZIP and the separately
published firmware against the official release asset SHA-256 digests and
checks that the enclosed application matches that firmware. The bootloader,
partition table, OTA initializer and application start at `0x2000`, `0x8000`,
`0xe000` and `0x10000`, respectively. CI records and verifies all four image
files against internal build provenance. Do not substitute images from
another device or build.
