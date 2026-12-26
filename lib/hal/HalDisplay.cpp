#include <HalDisplay.h>
#include <HalGPIO.h>
#include <Logging.h>
#include <PoolBudget.h>
#include <XteinkDetect.h>

#include <cstring>

#include "HalSpiBus.h"

namespace {
// Some SDK revisions omit the optional Quick Resume baseline restore API.
// Keep this check dependent on the display type so those revisions still build.
template <typename Display>
bool restoreVisibleFrameIfSupported(Display& display) {
  if constexpr (requires { display.restoreVisibleFrame(); }) {
    return display.restoreVisibleFrame();
  }
  // Older SDK revisions rely on the normal wake refresh instead.
  return false;
}

template <typename Display>
void readPanelGrayLevels(const Display& display, uint8_t (&levels)[4]) {
  if constexpr (requires { display.imageGrayLevels(levels); }) {
    display.imageGrayLevels(levels);
  }
}

template <typename Display>
void setReaderRefreshIfSupported(Display& display, bool reading) {
  if constexpr (requires { display.setReaderRefresh(reading); }) display.setReaderRefresh(reading);
}

template <typename Display>
bool retainedGrayscaleOverlayIfSupported(Display& display, uint16_t x, uint16_t y, uint16_t width, uint16_t height,
                                         bool restore) {
  if constexpr (requires { display.displayRetainedGrayscaleOverlay(x, y, width, height, restore); }) {
    return display.displayRetainedGrayscaleOverlay(x, y, width, height, restore);
  }
  return false;
}
}  // namespace

// Global HalDisplay instance
HalDisplay display;

#define SD_SPI_MISO 7

HalDisplay::HalDisplay() : einkDisplay(EPD_SCLK, EPD_MOSI, EPD_CS, EPD_DC, EPD_RST, EPD_BUSY) {}

HalDisplay::~HalDisplay() {}

void HalDisplay::imageGrayLevels(uint8_t (&levels)[4]) const { readPanelGrayLevels(einkDisplay, levels); }

void HalDisplay::startBegin() {
#if !defined(SIMULATOR) && FREEINK_SD_SDMMC && (FREEINK_DEVICE_X4PRO || FREEINK_DEVICE_X4CLASSIC)
  // A second call may occur while the earlier worker is still writing
  // hardwareReady. Check the main-task-owned join handle first.
  if (beginDone || hardwareReady) return;
  beginDone = xSemaphoreCreateBinaryStatic(&beginDoneStorage);
  // Initialization uses a temporary 6 KiB stack; it is returned before rendering.
  if (xTaskCreate(
          [](void* context) {
            auto* self = static_cast<HalDisplay*>(context);
            // SDMMC is physically separate from the panel SPI bus. Only this
            // boot worker can access the display before begin() joins it.
            // Retain the SPI lock for normal display operations and all shared-bus boards.
            self->beginHardwareOnIndependentBus();
            xSemaphoreGive(self->beginDone);
            vTaskDelete(nullptr);
          },
          "displayInit", 6144, this, 1, nullptr) != pdPASS) {
    beginDone = nullptr;
    LOG_ERR("HAL", "Display init task unavailable; using synchronous startup");
  }
#endif
}

void HalDisplay::beginHardware() {
  HalSpiBus::Lock spiLock;
  beginHardwareOnIndependentBus();
}

void HalDisplay::beginHardwareOnIndependentBus() {
#if !defined(SIMULATOR) && !FREEINK_MCU_C3
  freeink::applyXteinkDisplayController();
#endif
  if (gpio.deviceIsX3()) einkDisplay.setDisplayX3();
  einkDisplay.begin();
  hardwareReady = true;
}

void HalDisplay::begin(bool seamless) {
#ifndef SIMULATOR
  if (beginDone) {
    xSemaphoreTake(beginDone, portMAX_DELAY);
    beginDone = nullptr;
  }
#endif
  if (!hardwareReady) beginHardware();
  HalSpiBus::Lock spiLock;
  if (seamless) {
    // Defuse the SDK's X3 _x3InitialFullSyncsRemaining counter (no-op on X4)
    // so the first paint isn't promoted to FULL (~770ms). Skips the wakeup-
    // gated requestResync() below for the same reason.
    einkDisplay.skipInitialResync();
    return;
  }
  // Request resync after specific wakeup events to ensure clean display state.
  const auto wakeupReason = gpio.getWakeupReason();
  if (wakeupReason == HalGPIO::WakeupReason::PowerButton || wakeupReason == HalGPIO::WakeupReason::AfterFlash ||
      wakeupReason == HalGPIO::WakeupReason::Other) {
    einkDisplay.requestResync();
  }
}

#if FREEINK_DEVICE_EEGO_A4
uint8_t HalDisplay::calibrateVcom() {
  HalSpiBus::Lock spiLock;
  return einkDisplay.calibrateVcom();
}
#endif

void HalDisplay::clearScreen(uint8_t color) const { einkDisplay.clearScreen(color); }

void HalDisplay::drawImage(const uint8_t* imageData, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                           bool fromProgmem) const {
  einkDisplay.drawImage(imageData, x, y, w, h, fromProgmem);
}

void HalDisplay::drawImageTransparent(const uint8_t* imageData, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                      bool fromProgmem) const {
  einkDisplay.drawImageTransparent(imageData, x, y, w, h, fromProgmem);
}

EInkDisplay::RefreshMode convertRefreshMode(HalDisplay::RefreshMode mode) {
  switch (mode) {
    case HalDisplay::FULL_REFRESH:
      return EInkDisplay::FULL_REFRESH;
    case HalDisplay::HALF_REFRESH:
      return EInkDisplay::HALF_REFRESH;
    case HalDisplay::FAST_REFRESH:
    default:
      return EInkDisplay::FAST_REFRESH;
  }
}

void HalDisplay::displayBuffer(HalDisplay::RefreshMode mode, bool turnOffScreen) {
  HalSpiBus::Lock spiLock;

  if (gpio.deviceIsX3() && mode == RefreshMode::HALF_REFRESH) {
    einkDisplay.requestResync(1);
  }

  rejectPlainUiBaseline();
  einkDisplay.displayBuffer(convertRefreshMode(mode), turnOffScreen);
#if (FREEINK_DEVICE_X4PRO || FREEINK_DEVICE_X4CLASSIC) && FREEINK_FB_PSRAM && !defined(SIMULATOR)
  lastPaintWasPlainUi = !readerRefresh && !turnOffScreen && !einkDisplay.isInverted() && einkDisplay.displayCommitted();
#endif
}

void HalDisplay::displayWindow(uint16_t x, uint16_t y, uint16_t width, uint16_t height, bool turnOffScreen) {
  rejectPlainUiBaseline();
  HalSpiBus::Lock spiLock;
  einkDisplay.displayWindow(x, y, width, height, turnOffScreen);
}

bool HalDisplay::supportsBoundedMonochromeWindow() const {
  const auto* controller = getControllerName();
  return !gpio.deviceIsX3() && !isInverted() && controller && std::strcmp(controller, "UC8279") == 0;
}

bool HalDisplay::supportsMonochromeProgressWindow() const {
  const auto* controller = getControllerName();
  if (!controller || isInverted()) return false;
  // X3's UC8179 and Picco's SSD path fall back to ordinary Fast in this
  // SDK revision. X4-family UC8179 and EEGO support held-black updates.
  return supportsBoundedMonochromeWindow() || std::strcmp(controller, "UC8279C") == 0 ||
         (std::strcmp(controller, "UC8179") == 0 && (BoardConfig::isX4Pro() || BoardConfig::isX4Classic()));
}

bool HalDisplay::canUpdateGrayscaleWindow() const { return einkDisplay.canUpdateGrayscaleWindow(); }

bool HalDisplay::displayGrayscaleWindow(uint16_t x, uint16_t y, uint16_t width, uint16_t height) {
  rejectPlainUiBaseline();
  HalSpiBus::Lock spiLock;
  return einkDisplay.displayGrayscaleWindow(x, y, width, height);
}

void HalDisplay::setInverted(bool inverted) {
  HalSpiBus::Lock spiLock;
  if (einkDisplay.isInverted() != inverted) rejectPlainUiBaseline();
  einkDisplay.setInverted(inverted);
}

bool HalDisplay::restoreVisibleFrame() {
  rejectPlainUiBaseline();
#ifdef SIMULATOR
  return false;
#else
  HalSpiBus::Lock spiLock;
  return restoreVisibleFrameIfSupported(einkDisplay);
#endif
}

#if FREEINK_FB_PSRAM && !defined(SIMULATOR)
bool HalDisplay::tryStartBootLogo() {
  HalSpiBus::Lock spiLock;
  // Keep a complete snapshot for the driver's post-refresh baseline write.
  // Leave another frame of headroom beyond the normal EPUB reserve.
  const size_t bytes = getBufferSize();
  if (!einkDisplay.supportsAsyncShadowRefresh() || !MemoryBudget::canAllocatePsram(2 * bytes)) return false;
  rejectPlainUiBaseline();
  einkDisplay.displayBufferAsync(EInkDisplay::FAST_REFRESH);
  bootLogo = einkDisplay.isRefreshPending();
  return true;
}
#endif

void HalDisplay::displayBufferAsync(HalDisplay::RefreshMode mode) {
  rejectPlainUiBaseline();
  if (gpio.deviceIsX3() && mode == RefreshMode::HALF_REFRESH) {
    einkDisplay.requestResync(1);
  }

  einkDisplay.displayBufferAsyncNoShadow(convertRefreshMode(mode));
}

void HalDisplay::waitRefreshComplete() { einkDisplay.waitRefreshComplete(); }
#if FREEINK_DEVICE_PICCO
void HalDisplay::powerOffBetweenFrames() { einkDisplay.powerOffBetweenFrames(); }
#endif

bool HalDisplay::supportsAsyncRefresh() const { return einkDisplay.supportsAsyncRefresh(); }

bool HalDisplay::supportsTextPagePrerender() const {
  if (BoardConfig::isEegoA4() || BoardConfig::isMetalioEInk4Plus()) return true;
  const auto* controller = getControllerName();
  return (BoardConfig::isX4Pro() || BoardConfig::isX4Classic()) && controller &&
         (std::strcmp(controller, "UC8179") == 0 || std::strcmp(controller, "UC8279") == 0);
}

void HalDisplay::setRefreshIdleHook(void (*hook)(void*), void* context) {
  einkDisplay.setRefreshIdleHook(hook, context);
}

bool HalDisplay::isRefreshPending() const { return einkDisplay.isRefreshPending(); }

HalDisplay::GrayscaleCapabilities HalDisplay::grayscaleCapabilities(GrayscaleMode mode) const {
  return einkDisplay.grayscaleCapabilities(mode);
}

bool HalDisplay::supportsAsyncGrayscaleBase() const { return grayscaleCapabilities().asyncBase; }

bool HalDisplay::displayGrayscaleBase(GrayscaleMode mode, RefreshMode fallback, bool turnOffScreen) {
  rejectPlainUiBaseline();
  HalSpiBus::Lock spiLock;
  if (gpio.deviceIsX3() && fallback == HALF_REFRESH) einkDisplay.requestResync(1);
  return einkDisplay.displayGrayscaleBase(mode, convertRefreshMode(fallback), turnOffScreen);
}

void HalDisplay::refreshDisplay(HalDisplay::RefreshMode mode, bool turnOffScreen) {
  rejectPlainUiBaseline();
  HalSpiBus::Lock spiLock;

  if (gpio.deviceIsX3() && mode == RefreshMode::HALF_REFRESH) {
    einkDisplay.requestResync(1);
  }

  einkDisplay.refreshDisplay(convertRefreshMode(mode), turnOffScreen);
}

void HalDisplay::rejectPlainUiBaseline() {
#if FREEINK_FB_PSRAM && !defined(SIMULATOR)
  bootLogo = false;
#endif
#if (FREEINK_DEVICE_X4PRO || FREEINK_DEVICE_X4CLASSIC) && FREEINK_FB_PSRAM && !defined(SIMULATOR)
  lastPaintWasPlainUi = false;
#endif
}

bool HalDisplay::hasPlainUiBaselineForReaderEntry(bool fromBookSelection) {
#if (FREEINK_DEVICE_X4PRO || FREEINK_DEVICE_X4CLASSIC) && FREEINK_FB_PSRAM && !defined(SIMULATOR)
  HalSpiBus::Lock spiLock;
  // Only a deliberate selection may use a preceding UI paint. At startup
  // accept only our own default logo, after its controller baseline is synced.
  if (bootLogo) {
    einkDisplay.waitRefreshComplete();
    if (!einkDisplay.displayCommitted()) return false;
  } else if (!fromBookSelection || !lastPaintWasPlainUi) {
    return false;
  }
  const char* controller = getControllerName();
  return controller && (std::strcmp(controller, "UC8179") == 0 || std::strcmp(controller, "UC8279") == 0) &&
         einkDisplay.supportsAsyncRefresh() && !einkDisplay.refreshBusy();
#else
  (void)fromBookSelection;
  return false;
#endif
}

void HalDisplay::setReaderRefresh(bool reading) {
#if (FREEINK_DEVICE_X4PRO || FREEINK_DEVICE_X4CLASSIC) && FREEINK_FB_PSRAM && !defined(SIMULATOR)
  readerRefresh = reading;
#endif
#ifndef SIMULATOR
  // Drivers without reader-specific waveforms ignore the hint.
  setReaderRefreshIfSupported(einkDisplay, reading);
#else
  (void)reading;
#endif
}

void HalDisplay::setOverlayFullTone(bool fullTone) { einkDisplay.setOverlayFullTone(fullTone); }

bool HalDisplay::displayRetainedGrayscaleOverlay(uint16_t x, uint16_t y, uint16_t width, uint16_t height,
                                                 bool restore) {
  rejectPlainUiBaseline();
  HalSpiBus::Lock spiLock;
  return retainedGrayscaleOverlayIfSupported(einkDisplay, x, y, width, height, restore);
}

bool HalDisplay::isInverted() const { return einkDisplay.isInverted(); }

void HalDisplay::deepSleep() {
  rejectPlainUiBaseline();
  HalSpiBus::Lock spiLock;
  einkDisplay.deepSleep();
}

uint8_t* HalDisplay::getFrameBuffer() const { return einkDisplay.getFrameBuffer(); }

uint8_t* HalDisplay::lendFrameBufferStorage(uint32_t* sizeOut) { return einkDisplay.lendBuildStorage(sizeOut); }

void HalDisplay::returnFrameBufferStorage() { einkDisplay.returnBuildStorage(); }

void HalDisplay::copyGrayscaleBuffers(const uint8_t* lsbBuffer, const uint8_t* msbBuffer) {
  einkDisplay.copyGrayscaleBuffers(lsbBuffer, msbBuffer);
}

void HalDisplay::displayGrayscaleBase(RefreshMode fallback, bool turnOffScreen) {
  rejectPlainUiBaseline();
  // X3: a HALF or FULL fallback means the caller wants a clean base (e.g. the
  // sleep cover, a full-screen swap from arbitrary prior content). Without
  // this, the X3 grayscale base takes its gentle differential happy path and
  // the prior home/reader frame ghosts through the soft aa_pre_bw_mid
  // waveform. Forcing a resync makes displayGrayscaleBase clear first,
  // matching displayBuffer(HALF)/displayBuffer(FULL).
  if (gpio.deviceIsX3() && fallback != RefreshMode::FAST_REFRESH) {
    einkDisplay.requestResync(1);
  }

  einkDisplay.displayGrayscaleBase(convertRefreshMode(fallback), turnOffScreen);
}

void HalDisplay::preconditionGrayscale() { einkDisplay.preconditionGrayscale(); }

void HalDisplay::preconditionGrayscale(uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
  einkDisplay.preconditionGrayscale(x, y, w, h);
}

void HalDisplay::copyGrayscaleLsbBuffers(const uint8_t* lsbBuffer) { einkDisplay.copyGrayscaleLsbBuffers(lsbBuffer); }

void HalDisplay::copyGrayscaleMsbBuffers(const uint8_t* msbBuffer) { einkDisplay.copyGrayscaleMsbBuffers(msbBuffer); }

void HalDisplay::cleanupGrayscaleBuffers(const uint8_t* bwBuffer) { einkDisplay.cleanupGrayscaleBuffers(bwBuffer); }

void HalDisplay::displayGrayBuffer(bool turnOffScreen) {
  rejectPlainUiBaseline();
  HalSpiBus::Lock spiLock;
  einkDisplay.displayGrayBuffer(turnOffScreen);
}

void HalDisplay::writeGrayscalePlaneStrip(bool lsbPlane, const uint8_t* rows, uint16_t yStart, uint16_t numRows) {
  HalSpiBus::Lock spiLock;
  einkDisplay.writeGrayscalePlaneStrip(lsbPlane ? EInkDisplay::GRAY_PLANE_LSB : EInkDisplay::GRAY_PLANE_MSB, rows,
                                       yStart, numRows);
}

bool HalDisplay::shouldSkipImageBlanking() const {
  // Picco's driver handles cleanup after grayscale. Send the completed
  // monochrome or Night Mode page without a white image frame first.
  if (BoardConfig::isPicco()) return true;
  // CrossInk's extra white-image pass is redundant on UC8179. Its driver
  // always supports async display; the existing query also excludes inverted
  // output, a pending inversion transition, and an uninitialized driver.
  return BoardConfig::ACTIVE.displayController == BoardConfig::DisplayController::UC8179 &&
         einkDisplay.supportsAsyncRefresh();
}

bool HalDisplay::supportsStripGrayscale() const { return einkDisplay.supportsStripGrayscale(); }

const char* HalDisplay::getControllerName() const { return einkDisplay.getControllerName(); }

const char* HalDisplay::getPanelName() const { return einkDisplay.getPanelName(); }

uint16_t HalDisplay::getDisplayWidth() const { return einkDisplay.getDisplayWidth(); }

uint16_t HalDisplay::getDisplayHeight() const { return einkDisplay.getDisplayHeight(); }

uint16_t HalDisplay::getDisplayWidthBytes() const { return einkDisplay.getDisplayWidthBytes(); }

uint32_t HalDisplay::getBufferSize() const { return einkDisplay.getBufferSize(); }

bool HalDisplay::supportsDeferredGrayscaleBase() const {
#ifdef SIMULATOR
  return false;
#else
  return einkDisplay.supportsDeferredGrayscaleBase();
#endif
}

bool HalDisplay::displayGrayscaleBaseAsync(RefreshMode fallback) {
  rejectPlainUiBaseline();
#ifdef SIMULATOR
  displayGrayscaleBase(fallback);
  return false;
#else
  HalSpiBus::Lock spiLock;
  return einkDisplay.displayGrayscaleBaseAsync(convertRefreshMode(fallback));
#endif
}

#if CROSSINK_HAS_NATIVE_GRAY16
bool HalDisplay::supportsNativeGray16() const { return einkDisplay.supportsGray16Image(); }

bool HalDisplay::displayNativeGray16(uint8_t* pixels, const bool fast) {
  return einkDisplay.displayGray16Image(pixels, true, fast);
}

bool HalDisplay::setNativeGray16Levels(const uint8_t (*levels)[3]) { return einkDisplay.setGray16Levels(levels); }
#endif

void HalDisplay::controllerIdle() {
#ifndef SIMULATOR
  HalSpiBus::Lock spiLock;
  einkDisplay.controllerIdle();
#endif
}
