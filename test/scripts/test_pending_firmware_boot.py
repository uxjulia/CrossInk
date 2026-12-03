#!/usr/bin/env python3
"""Run the actual app rollback hook against supported and vendor-style OTA states."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
PLATFORM = ROOT / "src/platform"
MAIN = (ROOT / "src/main.cpp").read_text()
MANAGER = (ROOT / "src/activities/ActivityManager.cpp").read_text()

# Catch accidental reintroduction of early acceptance, network/USB sleep, or
# a dependency on creating the private directory before entering recovery.
setup = MAIN[MAIN.index("void setup() {"):MAIN.index("static bool handleSlideSwitch()")]
mount = setup.index("!Storage.begin()) {\n    auto description")
recovery = setup.index("if (recoveryFirmwareMode) {", mount)
migration = setup.index("const auto status = storageMigrationStatus()", recovery)
private = setup.index("Storage.ensureDirectoryExists(CROSSINK_STORAGE_ROOT)", migration)
assert mount < recovery < migration < private < setup.index("SETTINGS.loadFromFile();", private)
assert "finishBootInput();" not in setup[mount:recovery]  # SD mount failure isn't a valid boot
assert "finishBootInput();\n    return;" in setup[recovery:migration]
assert "builtInUiOnly=*/true" in setup[recovery:migration]
assert "if (pending_firmware_boot::pending()) break;" in setup
assert "!pending_firmware_boot::pending() && wakeupReason" in setup
assert setup.index("activityManager.goHome();", setup.index("if (pending_firmware_boot::pending()) {")) < setup.index("goToCrashReport()")
finish = MAIN[MAIN.index("static void finishBootInput"):MAIN.index("void setup()")]
assert finish.index("gpio.startButtonCapture()") < finish.index("mappedInputManager.update()") < finish.index("paintUsableBootScreen()") < finish.index("pending_firmware_boot::confirm()")
paint = MANAGER[MANAGER.index("bool ActivityManager::paintUsableBootScreen()"):MANAGER.index("void ActivityManager::loop(")]
assert paint.index("processPendingActivities()") < paint.index("currentActivity->isUsableBootScreen()") < paint.index("requestUpdateAndWait() == RequestUpdateResult::Rendered")
assert "isolatedInput || currentActivity->blocksGlobalInput()" in MANAGER
assert "activityManager.loop(/*isolatedInput=*/true)" in MAIN

with tempfile.TemporaryDirectory() as temp:
    d = Path(temp)
    (d/"Arduino.h").touch()
    (d/"Logging.h").write_text("#define LOG_ERR(...) ((void)0)\n")
    (d/"esp_ota_ops.h").write_text("""
enum esp_ota_img_states_t { NEW, ESP_OTA_IMG_PENDING_VERIFY, VALID, INVALID, ABORTED, UNDEFINED };
struct esp_partition_t {};
constexpr int ESP_OK = 0;
const esp_partition_t* esp_ota_get_running_partition();
int esp_ota_get_state_partition(const esp_partition_t*, esp_ota_img_states_t*);
int esp_ota_mark_app_valid_cancel_rollback();
""")
    harness = d/"main.cpp"
    common = [os.getenv("CXX", "c++"), "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I"+str(d), "-I"+str(PLATFORM), str(PLATFORM/"PendingFirmwareBoot.cpp"), str(harness), "-o", str(d/"test")]
    (d/"sdkconfig.h").write_text("#define CONFIG_APP_ROLLBACK_ENABLE 1\n")
    harness.write_text(r"""
#include <cassert>
#include "PendingFirmwareBoot.h"
#include "esp_ota_ops.h"
extern "C" bool verifyRollbackLater();
static esp_partition_t slot;
static bool running = true;
static esp_ota_img_states_t state = NEW;
static int readError = 0, acceptError = 0, accepts = 0;
const esp_partition_t* esp_ota_get_running_partition() { return running ? &slot : nullptr; }
int esp_ota_get_state_partition(const esp_partition_t* p, esp_ota_img_states_t* out) {
  assert(p == &slot); *out = state; return readError;
}
int esp_ota_mark_app_valid_cancel_rollback() { ++accepts; return acceptError; }
int main() {
  const esp_ota_img_states_t legacy[] = {NEW, VALID, INVALID, ABORTED, UNDEFINED};
  for (auto old : legacy) {state = old; assert(!verifyRollbackLater()); pending_firmware_boot::confirm(); assert(!accepts);}
  state = ESP_OTA_IMG_PENDING_VERIFY;
  running = false; assert(verifyRollbackLater() && !pending_firmware_boot::pending()); running = true;
  readError = -1; assert(verifyRollbackLater() && !pending_firmware_boot::pending()); readError = 0;
  assert(verifyRollbackLater() && pending_firmware_boot::pending() && !accepts);
  // A failed/never-reached UI milestone performs no state write.
  state = VALID; pending_firmware_boot::confirm(); assert(!accepts);
  state = ESP_OTA_IMG_PENDING_VERIFY; assert(verifyRollbackLater());
  readError = -1; pending_firmware_boot::confirm(); assert(!accepts); readError = 0;
  assert(verifyRollbackLater()); pending_firmware_boot::confirm(); assert(accepts == 1);
  pending_firmware_boot::confirm(); assert(accepts == 1);
  // Error from the platform is not retried in a flash-write loop.
  assert(verifyRollbackLater()); acceptError = -1; pending_firmware_boot::confirm();
  pending_firmware_boot::confirm(); assert(accepts == 2);
}
""")
    subprocess.run(common, check=True); subprocess.run([d/"test"], check=True)
    (d/"sdkconfig.h").write_text("")
    harness.write_text('#include <cassert>\n#include "PendingFirmwareBoot.h"\nint main() { assert(!pending_firmware_boot::pending()); pending_firmware_boot::confirm(); }')
    for args in [[], ["-DSIMULATOR"]]:
        subprocess.run(common+args, check=True); subprocess.run([d/"test"], check=True)
print("PASS: boot ordering, usable UI gates, pending/legacy OTA state matrix, rollback-disabled and simulator builds")
