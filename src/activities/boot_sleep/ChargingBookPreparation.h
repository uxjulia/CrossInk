#pragma once

#include <atomic>

class GfxRenderer;
class SleepActivity;

class ChargingBookPreparation {
 public:
  static bool hasExternalPower();
  explicit ChargingBookPreparation(bool (*powerPresent)() = hasExternalPower);
  bool pluggedIn() const { return powerPresent(); }
  // Runs once on the reader-sized render stack. A cable-only boot passes no sleep screen
  // because the panel already holds its final image.
  void render(GfxRenderer& renderer, SleepActivity* sleep);
  // Main-task wake tracking lives through the final screen and storage shutdown.
  bool pollWake();
  bool showedIndicator() const { return indicatorShown; }
  bool finishWake();
  void wait();

 private:
  bool (*powerPresent)();
  std::atomic<bool> cancel{false};
  std::atomic<bool> done{false};
  bool indicatorShown = false;  // Read by main only after the render lock is reacquired.
  bool shortWake;
  bool wakeArmed;
  bool wakeRequested = false;
  void scan(GfxRenderer& renderer, SleepActivity* sleep);
};
