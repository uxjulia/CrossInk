#pragma once

#include <cstddef>
#include <cstdint>

namespace SleepWakePolicy {

enum class Resume : uint8_t {
  Splash,
  Silent,
  Network,
  SplashlessWake,
};

constexpr bool hasValidSavedFrame(const bool exists, const size_t actualSize, const size_t expectedSize) {
  return exists && actualSize == expectedSize;
}

// A UC8279 X3 can skip its initial resync only after a saved Quick Resume frame
// has been verified. Other resume paths retain their existing behavior.
constexpr bool shouldInitializeSeamlessly(const Resume resume, const bool isUc8279X3, const bool hasValidFrame) {
  return resume != Resume::Splash && !(resume == Resume::SplashlessWake && isUc8279X3 && !hasValidFrame);
}

// Only a verified power-button deep-sleep wake can start an independent
// display bus before storage. Other routes retain their original sequencing.
constexpr bool canOverlapDisplayWithStorage(const bool verifiedSleepWake, const bool recovery, const bool panic,
                                            const bool pendingFirmware, const bool cablePreparation) {
  return verifiedSleepWake && !recovery && !panic && !pendingFirmware && !cablePreparation;
}

// The reader's own durable crash guard can also re-arm the splash, but only
// when there is no intervening frame restoration, recovery or refresh.
constexpr bool canCombineSplashRearmWithReaderGuard(const bool canResumeReader, const bool pendingFirmware,
                                                    const bool panic, const bool restoreSleepFrame,
                                                    const bool recoverSleepFrame, const bool clearWakeGhosting) {
  return canResumeReader && !pendingFirmware && !panic && !restoreSleepFrame && !recoverSleepFrame &&
         !clearWakeGhosting;
}

}  // namespace SleepWakePolicy
