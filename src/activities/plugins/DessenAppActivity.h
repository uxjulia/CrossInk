#pragma once
#if CROSSPOINT_DESSEN_APPS

#include <FreeInkUIGfxRenderer.h>
#include <Memory.h>
#include <freeink/DessenFreeInk.h>

#include <atomic>
#include <memory>
#include <string>

#include "CrosspointServices.h"
#include "activities/Activity.h"

// Runs one dessen app (a sandboxed RV32IM binary, e.g. <plugin dir>/app.bin)
// full-screen. The app draws through the same FreeInkUI target as the
// firmware's own screens and receives confirm/back/prev/next/tap events.
// Holding Back for a second always leaves, so an app cannot trap the user.
class DessenAppActivity final : public Activity {
 public:
  DessenAppActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string appPath,
                    bool homeLauncher = false, bool fromCatalog = false);

  void onEnter() override;
  void onExit() override;
  bool isHomeActivity() const override { return homeLauncher; }
  bool isUsableBootScreen() const override { return false; }
#if CROSSINK_HAS_NATIVE_GRAY16
  // A guest redraw may be incremental; its retained overlay snapshot contains only BW.
  bool wantsNativeGrayFrame() const override { return false; }
#endif
  bool allowGlobalHomeSwipeGesture() const override { return false; }
  bool allowFrontlightPanelGesture() const override { return frameStored; }
  void loop() override;
  void render(RenderLock&&) override;
  bool handleHomeGesture() override;

 private:
  // Every app gets one fixed block; nothing else is allocated while it runs.
  // The app declares how much memory it wants in its image header; we allocate
  // exactly that (one block), capped for sanity. On PSRAM boards a block over
  // ~4 KB lands in PSRAM automatically, so apps can ask for hundreds of KB.
#ifdef BOARD_HAS_PSRAM
  static constexpr uint32_t MAX_APP_MEMORY = 4u * 1024 * 1024;
#else
  static constexpr uint32_t MAX_APP_MEMORY = 128u * 1024;  // C3: internal RAM only
#endif

  bool loadApp();
  void releaseGuest();  // caller holds RenderLock
  // home: the reader pressed Home, so leave as Home does.
  void leaveApp(bool home = false);
  void openKeyboard();       // service asked for text input
  bool storeOverlayFrame();  // best effort, under RenderLock
  void showFrame();          // the app's frame to the panel, and kept for overlays

  std::string appPath;
  const bool homeLauncher;
  const bool fromCatalog;
  freeink::ui::GfxRendererTarget uiTarget;
  HeapByteBuffer memory;
  // host, pendingInput: written by the render task and by loop() under RenderLock.
  dessen::FreeInkHost host;
  freeink::ui::InputSnapshot pendingInput{};
  dessen::FreeInkHost::Swipe pendingSwipe = dessen::FreeInkHost::SwipeNone;
  std::unique_ptr<CrosspointServices> services;
  // The app's last drawn frame is snapshotted so it can be restored when a
  // system overlay (e.g. the frontlight panel) pops: the app is parked in
  // wait_event and cannot repaint itself, so the overlay would otherwise linger
  // until the app next draws.
  std::atomic<bool> frameStored{false};
  bool loaded = false;
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  bool firstRefresh = true;
#endif
  HeapByteBuffer savedFrame;
  // A frame the app refreshed while the Back that stopped its download was
  // on the way: kept off the panel, shown only if that Back draws nothing.
  bool frameHeld = false;
};

#endif  // CROSSPOINT_DESSEN_APPS
