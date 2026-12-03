# Physical release bench: X3, X4, X4 Pro

Use this gate for SDK, bootloader, flash and OTA changes. QEMU tests command
ordering and failure handling, but cannot reproduce electrical flash timing
or prove real Wi-Fi scans work. A pass is for one exact image on one bench
unit. It does not certify locked devices or other hardware revisions.

## Prepare

- Use your own **unlocked** bench reader, connected directly over USB, with
  known working USB recovery. Run separately for X4 Pro (ESP32-S3) and X3 or
  X4 (ESP32-C3). Use a spare test SD card, not the reader's daily card.
- Have two **different**, trusted, app-only CrossInk BINs for that profile:
  the exact release candidate and a known-good release for the SD update.
  Obtain both SHA-256 values from trusted release artifacts. Copy just the
  known-good BIN onto the spare card. Keep it mounted for the script's hash
  check, then eject it when prompted. Do not use a factory/full-flash BIN.
- Use Python 3 with pyserial for the live test, esptool 5.x, and Espressif
  OpenOCD with the built-in ESP32 USB-JTAG board configs. Know the test
  reader's serial port and base MAC in advance. Have a known nearby 2.4 GHz
  Wi-Fi SSID visible; no password is needed for the scan.
- Close serial monitors and do not change the cable or target during a run.

## Run

Preflight is the default and does not touch USB, SD, or the reader:

```sh
python3 scripts/run_firmware_bench.py --device x4-pro \
  --candidate /path/to/candidate.bin --candidate-sha CANDIDATE_SHA256 \
  --recovery /path/to/known-good.bin --recovery-sha KNOWN_GOOD_SHA256
```

Use `--device x3` or `--device x4` for the C3 profiles. They use the shared
X3/X4 firmware image, but the selected name identifies the physical bench
profile being checked. For the live run, add:

```sh
  --run --port /dev/cu.usbmodemXXXX --mac AA:BB:CC:DD:EE:FF \
  --sd-copy /Volumes/BENCH/known-good.bin \
  --openocd /path/to/espressif/openocd \
  --openocd-scripts /path/to/espressif/openocd/share/openocd/scripts \
  --report /path/to/new-bench-result.json
```

The tool does not issue write commands over USB. Start from the known-good
release, then put the exact candidate on with an **app-only USB install** when
prompted. Do not use a full/merged flash action or replace the bootloader or
partition table. The bench verifies the bootloader bytes stayed unchanged.
This tests candidate → known-good via SD; it does not certify the reverse
direction. The script checks the partition table and OTA selection,
reads back the selected slot, and compares its full app hash. It verifies
the running app's ELF fingerprint through the memory-mapped descriptor as
a separate check against bootloader fallback. Its USB reads can reboot the
reader. It briefly stops and resumes the awake CPU to sample
the SPI0/SPI1 clock registers over JTAG, with OpenOCD flash support disabled.
A clock beyond the image limit is a failure; an ambiguous clock reading is
not counted as a pass. It reboots normally after sampling so the measured
Wi-Fi/SD update does not run with JTAG-altered watchdog state.

Follow the prompts on the physical device: open **Settings → System → Wi-Fi
Networks**, confirm the familiar SSID is visible, then use **SD Card Firmware
Update**. Only you can confirm the SD write on the reader. The script checks
fresh scan/update logs in order, including the first software restart and
entry into the normal event loop, and
watches for flash, chip-read, NVS and reset errors. If a USB reconnect loses
those logs, the test does not pass. After restart, it checks the confirmed
OTA selection and reads back
the full known-good BIN in the other slot. A pass records both image hashes
and clock evidence plus a bootloader hash without saving MACs, SSIDs,
passwords, or raw dumps. A final normal reboot leaves the watchdogs enabled.

This is a guided test. The operator confirms the visible SSID, update prompt,
and usable Home screen because release builds don't expose a USB UI-control
API. JTAG samples the clock while the candidate is running; the subsequent
SD write and readback provide the end-to-end check, not a claim about every
electrical signal on the flash bus. Unsupported bootloader/partition layouts,
a missing JTAG interface, or absent serial markers are blockers, not passes.
