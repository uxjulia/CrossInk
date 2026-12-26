#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "AppCapabilities.h"
#include "components/themes/BaseTheme.h"

#if CROSSINK_APP_CAP_TOUCH
class TouchRegistry {
 public:
  enum Kind : uint8_t { Item = 0, Back = 1, Tab = 2, Cover = 3, Button = 4, Footnote = 5 };

  static TouchRegistry& getInstance();

  void setEnabled(bool enabled) { enabled_.store(enabled); }
  bool isEnabled() const { return enabled_.load(); }

  void beginFrame();
  void add(const Rect& rect, int id, Kind kind);
  void publish();
  void clear();
  bool hitTest(int x, int y, Kind kind, int& outId) const;

 private:
  static constexpr size_t CAPACITY = 64;

  struct Target {
    Target() : rect(0, 0, 0, 0), id(-1), kind(Item) {}
    Target(const Rect& rect, int16_t id, uint8_t kind) : rect(rect), id(id), kind(kind) {}

    Rect rect;
    int16_t id;
    uint8_t kind;
  };

  // Atomically track the visible buffer and the screen's invalidation epoch.
  // clear() must not mutate the render task's working buffer or allow an
  // in-flight render of the outgoing screen to publish after navigation.
  static constexpr uint32_t INDEX = 1;
  static constexpr uint32_t VALID = 2;
  static constexpr uint32_t EPOCH_STEP = 4;

  std::array<std::array<Target, CAPACITY>, 2> buffers_{};
  std::array<size_t, 2> counts_{0, 0};
  std::atomic<uint32_t> live_{0};
  std::atomic<bool> enabled_{false};
  uint32_t frameState_ = 0;
  uint8_t building_ = 0;
  bool frameOpen_ = false;  // Renderer-owned; closed on the first publish.
};
#else
// Header-only empty type lets shared render code compile while the compiler
// removes every registration call from button-only images.
class TouchRegistry {
 public:
  enum Kind : uint8_t { Item = 0, Back = 1, Tab = 2, Cover = 3, Button = 4, Footnote = 5 };

  static TouchRegistry& getInstance() {
    static TouchRegistry instance;
    return instance;
  }

  // Keep no-touch stubs as instance methods so the API matches touch builds.
  // cppcheck-suppress-begin functionStatic
  constexpr void setEnabled(bool) {}
  constexpr bool isEnabled() const { return false; }
  constexpr void beginFrame() {}
  constexpr void add(const Rect&, int, Kind) {}
  constexpr void publish() {}
  constexpr void clear() {}
  constexpr bool hitTest(int, int, Kind, int&) const { return false; }
  // cppcheck-suppress-end functionStatic
};
#endif
