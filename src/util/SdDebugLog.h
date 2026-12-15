#pragma once

namespace SdDebugLog {

// UI, storage writes and lifecycle calls belong to the main task. Producers
// only enqueue already-formatted CrossInk messages; they never touch storage.
bool active();
bool start();
bool stop();
void poll();
void resumeAfterSleep(bool sleepWake);
void beforeSleep();
void beforeUsbDrive();

}  // namespace SdDebugLog
