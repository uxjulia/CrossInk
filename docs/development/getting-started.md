---
title: Getting Started
parent: Development
nav_order: 1
---

# Getting Started

This guide helps you build and run CrossInk locally.

## Prerequisites

- PlatformIO Core (`pio`) or VS Code + PlatformIO IDE
- Python 3.8+
- `clang-format` 21+ in your `PATH` (CI uses clang-format 21)
- USB-C cable
- A supported reader for hardware testing

If `./bin/clang-format-fix` fails with either of these errors, install clang-format 21:

- `clang-format: No such file or directory`
- `.clang-format: error: unknown key 'AlignFunctionDeclarations'`

Examples:

```sh
# Debian/Ubuntu (try this first)
sudo apt-get update && sudo apt-get install -y clang-format-21

# If the package is unavailable, add LLVM apt repo and retry
wget https://apt.llvm.org/llvm.sh
chmod +x llvm.sh
sudo ./llvm.sh 21
sudo apt-get update
sudo apt-get install -y clang-format-21

# macOS (Homebrew)
brew install clang-format
```

Then verify:

```sh
clang-format-21 --version
```

The reported major version must be 21 or newer.

## Clone and initialize

```sh
git clone --recursive https://github.com/uxjulia/CrossInk
cd CrossInk
```

If you already cloned without submodules:

```sh
git submodule update --init --recursive
```

## Build

```sh
pio run -e simulator -j1
pio run -e default -j1
```

Always select one environment for your exact device and use `-j1`. The current firmware targets in `platformio.ini` are:

| Device | Production | Debug |
| --- | --- | --- |
| Xteink X3 / X4 | `default` | `debug` |
| Xteink X4 Classic | `x4-classic` | `x4-classic-debug` |
| Xteink X4 Pro | `x4-pro` | `x4-pro-debug` |
| Seeed Studio Sticky | `sticky` | `sticky-debug` |
| EEGO Reader A4 | `eego_a4` | `eego_a4-debug` |
| BOOX Picco | `picco` | `picco-debug` |
| Metalio E4 Plus | `metalio-eink4-plus` | `metalio-eink4-plus-debug` |

See `platformio.ini` for the current environments and
[device-specific guides](./README.md) for flashing and hardware checks. Metalio E4 Plus requires PlatformIO Core 6.2.0 and its own S31 toolchain; see [Metalio](../metalio-eink4-plus.md).

The S3 debug environments log errors and info by default. To include verbose debug logs,
set `s3_debug_log_level = 2` under `[crossink]` in `platformio.local.ini`.

### Font download hosting

Font downloads accept a `CROSSINK_FONT_BASE_URL` build environment
variable to use a custom host. When it is unset, font downloads use the matching
versioned GitHub release in `uxjulia/crossink-fonts`, including its individual
font files.

Use an HTTP or HTTPS URL ending in `/`. Firmware appends
`sd-fonts-m<manifest-version>-b<font-version>/fonts.json`, so point the variable
at the parent directory of those versioned folders. The catalog's `baseUrl`
should also point at your own font files.

For GitHub release and release-candidate builds, add `CROSSINK_FONT_BASE_URL`
under **Settings → Secrets and variables → Actions → Variables**. For local
builds, export the same environment variable before running PlatformIO.
The separate `CROSSINK_ASSET_BASE_URL` setting controls language and hyphenation
downloads.

HTTP remains supported for public font hosting. HTTPS font downloads use the
streaming wolfSSL transport already used by other network features, avoiding
the esp_http_client path that has stalled on ESP32-C3 devices. Downloaded font
files are validated by CRC before installation.

## Flash

```sh
pio run -e default --target upload
```

## Validation

```sh
./bin/clang-format-fix
pio check -e default --fail-on-defect low --fail-on-defect medium --fail-on-defect high
pio run -e default -j1
```

## What to read next

- [Architecture Overview](./architecture.md)
- [Testing and Debugging](./testing-debugging.md)
