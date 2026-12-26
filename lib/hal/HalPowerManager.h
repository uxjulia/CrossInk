#pragma once

#include <Arduino.h>
#include <BatteryMonitor.h>
#include <InputManager.h>
#include <Logging.h>
#include <Wire.h>
#include <freertos/semphr.h>

#include <cassert>

#include "HalGPIO.h"

#if FREEINK_DEVICE_PICCO
#include <BatteryEstimate.h>
#endif

// The firmware exposes opt-in battery telemetry. A constrained custom build
// can omit it; the simulator's stand-in HAL does not define it.
#ifndef CROSSINK_BATTERY_DIAG_LOG
#define CROSSINK_BATTERY_DIAG_LOG 1
#endif

class HalPowerManager;
extern HalPowerManager powerManager;  // Singleton

class HalPowerManager {
  int normalFreq = 0;  // MHz
  bool isLowPower = false;
  bool batteryCalibrationPending = false;

  mutable int _batteryCachedPercent = 0;  // Last read battery percentage * 10 (0-1000); callers divide by 10 (ADC/X4
                                          // path only — I2C/X3 path stores 0-100 directly)
  mutable unsigned long _batteryLastPollMs = 0;  // Timestamp of last battery read in milliseconds
  mutable bool _batteryPollStarted = false;      // Zero percent and millis() == 0 are valid samples.
  mutable bool _adcPowerStateKnown = false;
  mutable bool _adcPowerState = false;

#if FREEINK_DEVICE_PICCO
  mutable BatteryEstimate _batteryEstimate;
  mutable uint64_t _batterySampleRtcMs = 0;
  bool _batteryResumed = false;
  uint16_t getPiccoBatteryPercentage() const;
#endif

  uint32_t graceStartedMs = 0;
  uint32_t graceDurationMs = 0;
  uint32_t lockCount = 0;                 // Overlapping jobs keep full speed until the last lock ends.
  SemaphoreHandle_t modeMutex = nullptr;  // Protect access to lockCount and CPU mode

 public:
#if defined(BOARD_HAS_PSRAM)
  static constexpr int LOW_POWER_FREQ = 80;  // MHz
#else
  static constexpr int LOW_POWER_FREQ = 10;  // MHz
#endif
  static constexpr unsigned long IDLE_POWER_SAVING_MS = 1000;  // ms
  static constexpr unsigned long BATTERY_POLL_MS = 30000;      // ms

  void begin();

  // Main-loop only, with rendering excluded while the gauge is reconfigured.
  // Returns true while another short calibration step is needed.
  bool updateBatteryCalibration();

  // Control CPU frequency for power saving
  void setPowerSaving(bool enabled);
  void deferPowerSaving(uint32_t durationMs);

  // Setup wake up GPIO and enter deep sleep
  // Should be called inside main loop() to handle the lockCount
  void startDeepSleep(HalGPIO& gpio) const;
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  [[noreturn]] void sleepOnExpanderKey() const;
#endif
  using ChargerStatus = BatteryMonitor::Status;
#if FREEINK_DEVICE_PICCO
  // Called once at startup. USB light-sleep wakes use an intentional restart.
  void restoreBatteryAfterSleep(bool usbSleepWake);
  // Remain in light sleep on USB power; true means Power requested wake.
  // afterPoll observes the same charger read after any overlay repaint.
  bool holdWhileUsbPowered(HalGPIO& gpio, void (*onStatus)(void*, bool charging, uint16_t percent) = nullptr,
                           void* context = nullptr, void (*afterPoll)(void*, const ChargerStatus&) = nullptr) const;
#endif

  // Get battery percentage (range 0-100)
  uint16_t getBatteryPercentage() const;
  // A failed reading is distinct from a true 0%; does not change the UI estimate.
  bool readBatteryPercentage(uint16_t& percent) const;

#if CROSSINK_BATTERY_DIAG_LOG
  // Raw battery telemetry. The logger only samples when the user opts in.
  struct BatteryDiagnostics {
    uint16_t soc = 0;         // 0-100, as reported by the backend
    uint16_t millivolts = 0;  // cell voltage; gauge boards report it directly
    bool charging = false;
    // Each field can fail independently, so a valid zero stays distinguishable
    // from an unread one.
    bool socKnown = false;
    bool millivoltsKnown = false;
    bool chargingKnown = false;
    uint16_t displayedPercent = 0;
    bool displayedKnown = false;
    bool externalPower = false;
    bool externalPowerKnown = false;
    bool chargeComplete = false;
    bool chargeCompleteKnown = false;
    int16_t chargerStatus = -1;
    int16_t estimateState = -1;
    uint32_t settlingMs = 0;
    uint32_t sampleAgeMs = 0;
    bool resumed = false;
  };

  // Samples the battery backend directly, bypassing getBatteryPercentage()'s
  // poll cache and smoothing, or reuse the charger sample from this USB poll. Returns false when
  // the active board reports no battery telemetry at all.
  bool getBatteryDiagnostics(BatteryDiagnostics& out, const ChargerStatus* observed = nullptr) const;
#endif

  // RAII helper class to manage power saving locks
  // Usage: create an instance of Lock in a scope to disable power saving, for example when running a task that needs
  // full performance. Power saving is allowed again after the last Lock instance is destroyed.
  class Lock {
    friend class HalPowerManager;

   public:
    explicit Lock();
    ~Lock();

    // Non-copyable and non-movable
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
    Lock(Lock&&) = delete;
    Lock& operator=(Lock&&) = delete;
  };
};
