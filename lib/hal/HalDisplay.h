#pragma once
#include <Arduino.h>
#include <EInkDisplay.h>
#ifndef SIMULATOR
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#endif

// The S31 SDK exposes native packed grayscale. Other panels keep their existing paths.
#if !defined(SIMULATOR) && defined(FREEINK_HAS_GRAY16) && FREEINK_DEVICE_METALIO_EINK4_PLUS
#define CROSSINK_HAS_NATIVE_GRAY16 1
#else
#define CROSSINK_HAS_NATIVE_GRAY16 0
#endif

class HalDisplay {
 public:
  using GrayscaleMode = freeink::GrayscaleMode;
  using GrayscaleCapabilities = freeink::GrayscaleCapabilities;
  using GrayscaleBase = freeink::GrayscaleBase;
  GrayscaleCapabilities grayscaleCapabilities(GrayscaleMode mode = GrayscaleMode::Overlay) const;
  // Reads panel tones if the SDK implements calibration; otherwise leaves the caller defaults intact.
  void imageGrayLevels(uint8_t (&levels)[4]) const;
  // Constructor with pin configuration
  HalDisplay();

  // Destructor
  ~HalDisplay();

  // Refresh modes
  enum RefreshMode {
    FULL_REFRESH,  // Full refresh with complete waveform
    HALF_REFRESH,  // Half refresh (1720ms) - balanced quality and speed
    FAST_REFRESH   // Fast refresh using custom LUT
  };

#if CROSSINK_HAS_NATIVE_GRAY16
  bool supportsNativeGray16() const;
  bool displayNativeGray16(uint8_t* pixels, bool fast);
  bool setNativeGray16Levels(const uint8_t (*levels)[3]);
#endif

  bool displayGrayscaleBase(GrayscaleMode mode, RefreshMode fallback, bool turnOffScreen = false);

  // Pass seamless=true on any path where the panel already shows the
  // content it should after begin() returns (silent reboot's popup,
  // sleep-wake with a restored buffer). Skips the wakeup-gated
  // requestResync() and defuses the SDK's X3 _x3InitialFullSyncsRemaining
  // counter; otherwise the first two paints get promoted to FULL
  // (~770ms each on X3).
  void begin(bool seamless = false);
  // Starts hardware initialization on SDMMC S3 boards; begin() joins it before
  // applying wake policy. SPI boards keep their existing synchronous path.
  void startBegin();

  // Selected SDK driver identity; nullptr before display initialization.
  const char* getControllerName() const;
  const char* getPanelName() const;
#if FREEINK_DEVICE_EEGO_A4
  // Returns the saved median VCOM, or zero when the previous value was kept.
  uint8_t calibrateVcom();
#endif

  // Display dimensions
  static constexpr uint16_t DISPLAY_WIDTH = EInkDisplay::DISPLAY_WIDTH;
  static constexpr uint16_t DISPLAY_HEIGHT = EInkDisplay::DISPLAY_HEIGHT;
  static constexpr uint16_t DISPLAY_WIDTH_BYTES = DISPLAY_WIDTH / 8;
  static constexpr uint32_t BUFFER_SIZE = DISPLAY_WIDTH_BYTES * DISPLAY_HEIGHT;

  // Frame buffer operations
  void clearScreen(uint8_t color = 0xFF) const;
  void drawImage(const uint8_t* imageData, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                 bool fromProgmem = false) const;
  void drawImageTransparent(const uint8_t* imageData, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                            bool fromProgmem = false) const;

  void displayBuffer(RefreshMode mode = RefreshMode::FAST_REFRESH, bool turnOffScreen = false);
  void displayWindow(uint16_t x, uint16_t y, uint16_t width, uint16_t height, bool turnOffScreen);
  // True only on the pinned SDK driver that bounds the monochrome waveform's scan.
  bool supportsBoundedMonochromeWindow() const;
  bool supportsMonochromeProgressWindow() const;
  bool canUpdateGrayscaleWindow() const;
  bool displayGrayscaleWindow(uint16_t x, uint16_t y, uint16_t width, uint16_t height);
  // Persistently invert panel output while leaving framebuffer drawing in its
  // normal logical colors.
  void setInverted(bool inverted);
  // Called under RenderLock around book-page presentation, including its AA pass.
  void setReaderRefresh(bool reading);
  // Short-lived eligibility, not a request to reset the driver or skip resync.
  bool hasPlainUiBaselineForReaderEntry(bool fromBookSelection);
  void setOverlayFullTone(bool fullTone);
  bool displayRetainedGrayscaleOverlay(uint16_t x, uint16_t y, uint16_t width, uint16_t height, bool restore);
  // Restore the controller's old-image plane from the saved Quick Resume frame.
  // Returns false when the SDK or panel cannot support a differential first paint.
  bool restoreVisibleFrame();
  // Non-blocking refresh (shadow-free): starts the panel waveform and returns
  // while the panel refreshes on its own. The framebuffer must stay untouched
  // until waitRefreshComplete(), and the caller must rebuild the differential
  // baseline before the next differential update (the tiled grayscale cleanup
  // does). Panels without deferral fall back to a blocking refresh.
  void displayBufferAsync(RefreshMode mode = RefreshMode::FAST_REFRESH);
  // Block until a pending deferred refresh completes (no-op when none is).
  void waitRefreshComplete();
#if FREEINK_DEVICE_PICCO
  void powerOffBetweenFrames();
#endif
  // True when displayBufferAsync() genuinely overlaps (panel driver defers);
  // false where it falls back to a blocking refresh.
  bool supportsAsyncRefresh() const;
#if FREEINK_FB_PSRAM && !defined(SIMULATOR)
  bool tryStartBootLogo();
  bool bootLogoPending() const { return bootLogo && isRefreshPending(); }
#endif
  bool supportsTextPagePrerender() const;
  void setRefreshIdleHook(void (*hook)(void*), void* context);
  bool isRefreshPending() const;
  // True when the normal async refresh is equivalent to the panel's grayscale
  // base pass. X3 has a dedicated grayscale waveform and must stay blocking.
  bool supportsAsyncGrayscaleBase() const;
  bool supportsDeferredGrayscaleBase() const;
  bool displayGrayscaleBaseAsync(RefreshMode fallback);
  void refreshDisplay(RefreshMode mode = RefreshMode::FAST_REFRESH, bool turnOffScreen = false);
  bool isInverted() const;

  // Power management
  void deepSleep();
  // Caller holds RenderLock; parks the controller without changing device sleep or frontlight.
  void controllerIdle();

  // Access to frame buffer
  uint8_t* getFrameBuffer() const;

  // Lend the framebuffer's ~48 KB STORAGE to a memory-hungry phase (chapter
  // builds) without freeing it: the allocation never moves, so repeated loans
  // cannot fragment the heap (free+realloc measurably did). No display calls
  // between lend and return; the panel keeps its last refreshed image. The
  // buffer comes back white — redraw fully. Returns nullptr if already lent.
  uint8_t* lendFrameBufferStorage(uint32_t* sizeOut);
  void returnFrameBufferStorage();

  // X3 grayscale preconditioning (OEM "AA-pre-BW(mid)" settle pass), windowed
  // to the gray region in physical panel coordinates (no-arg = full frame).
  // Call after the BW base frame is displayed and before the grayscale planes
  // are written; no-op on X4. See EInkDisplay::preconditionGrayscale.
  void preconditionGrayscale();
  void preconditionGrayscale(uint16_t x, uint16_t y, uint16_t w, uint16_t h);

  // Display the framebuffer as the base frame for a grayscale overlay that
  // follows. X3 uses the OEM differential base waveform ("AA-pre-BW(mid)");
  // other panels display normally with `fallback` mode (previous behavior).
  // Forces the same X3 resync that displayBuffer(HALF)/displayBuffer(FULL) do
  // whenever `fallback` isn't FAST_REFRESH, so a HALF/FULL caller gets a clean
  // base instead of ghosting through the differential waveform.
  void displayGrayscaleBase(RefreshMode fallback = HALF_REFRESH, bool turnOffScreen = false);

  void copyGrayscaleBuffers(const uint8_t* lsbBuffer, const uint8_t* msbBuffer);
  void copyGrayscaleLsbBuffers(const uint8_t* lsbBuffer);
  void copyGrayscaleMsbBuffers(const uint8_t* msbBuffer);
  void cleanupGrayscaleBuffers(const uint8_t* bwBuffer);

  void displayGrayBuffer(bool turnOffScreen = false);

  // Tiled grayscale: stream one band of a plane (lsbPlane selects LSB/MSB RAM)
  // straight to the controller; supportsStripGrayscale() gates the path. See
  // EInkDisplay::writeGrayscalePlaneStrip.
  void writeGrayscalePlaneStrip(bool lsbPlane, const uint8_t* rows, uint16_t yStart, uint16_t numRows);
  // Firmware policy for the reader's extra white-image refresh.
  bool shouldSkipImageBlanking() const;
  bool supportsStripGrayscale() const;

  // Runtime geometry passthrough
  uint16_t getDisplayWidth() const;
  uint16_t getDisplayHeight() const;
  uint16_t getDisplayWidthBytes() const;
  uint32_t getBufferSize() const;

 private:
  void beginHardware();
  void beginHardwareOnIndependentBus();
  bool hardwareReady = false;
#if FREEINK_FB_PSRAM && !defined(SIMULATOR)
  bool bootLogo = false;
#endif
#if (FREEINK_DEVICE_X4PRO || FREEINK_DEVICE_X4CLASSIC) && FREEINK_FB_PSRAM && !defined(SIMULATOR)
  bool lastPaintWasPlainUi = false;
  bool readerRefresh = false;
#endif
  void rejectPlainUiBaseline();
#ifndef SIMULATOR
  StaticSemaphore_t beginDoneStorage{};
  SemaphoreHandle_t beginDone = nullptr;
#endif
  EInkDisplay einkDisplay;
};

extern HalDisplay display;
