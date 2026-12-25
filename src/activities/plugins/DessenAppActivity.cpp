#if CROSSPOINT_DESSEN_APPS
#include "DessenAppActivity.h"

#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <esp_random.h>
#include <sdk/dessen_abi.h>  // DSN_HOME_*

#include <utility>

#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "activities/RenderLock.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UiAppHelpers.h"
#include "util/DessenPathPolicy.h"
#include "util/HomeApps.h"

namespace fui = freeink::ui;

namespace {
constexpr unsigned long FORCE_QUIT_HOLD_MS = 1000;
// Yield to firmware input regularly even if an app never waits for an event.
// Keep this bounded on a single-core reader; the next loop requests another pass.
constexpr uint32_t STEP_BUDGET = 50000;
constexpr int MAX_STEPS_PER_RENDER = 4;

bool hasEvent(const fui::InputSnapshot& s) {
  return s.confirm || s.back || s.prev || s.next || (s.touchReleased && s.touchX >= 0);
}
}  // namespace

DessenAppActivity::DessenAppActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string appPath,
                                     bool homeLauncher, bool fromCatalog)
    : Activity("DessenApp", renderer, mappedInput),
      appPath(std::move(appPath)),
      homeLauncher(homeLauncher),
      fromCatalog(fromCatalog),
      uiTarget(makeUiTarget(renderer)) {}

bool DessenAppActivity::loadApp() {
  if (!isInstalledDessenApp(appPath, homeLauncher)) return false;
  HalFile file;
  if (!Storage.openFileForRead("DSN", appPath, file)) return false;
  const size_t size = file.fileSize();
  // Peek the header for the memory block the app asked for (2nd u32, little-endian).
  uint8_t hdr[DSN_HEADER_SIZE];
  if (file.isDirectory() || size < DSN_HEADER_SIZE ||
      file.read(hdr, DSN_HEADER_SIZE) != static_cast<int>(DSN_HEADER_SIZE)) {
    file.close();
    return false;
  }
  const auto readHeaderWord = [&](size_t offset) {
    return uint32_t(hdr[offset]) | uint32_t(hdr[offset + 1]) << 8 | uint32_t(hdr[offset + 2]) << 16 |
           uint32_t(hdr[offset + 3]) << 24;
  };
  const uint32_t memSize = readHeaderWord(4);
  if (readHeaderWord(0) != DSN_MAGIC || readHeaderWord(12) != DSN_API_VERSION || readHeaderWord(8) >= size ||
      (readHeaderWord(8) & 3) || (memSize & 15)) {
    LOG_ERR("DSN", "Invalid app header: magic=%08x size=%u entry=%u ABI=%08x file=%u",
            static_cast<unsigned>(readHeaderWord(0)), static_cast<unsigned>(memSize),
            static_cast<unsigned>(readHeaderWord(8)), static_cast<unsigned>(readHeaderWord(12)),
            static_cast<unsigned>(size));
    file.close();
    return false;
  }
#ifdef BOARD_HAS_PSRAM
  const uint32_t memoryLimit = psramHeapAvailable() ? MAX_APP_MEMORY : 128u * 1024;
#else
  constexpr uint32_t memoryLimit = MAX_APP_MEMORY;
#endif
  if (memSize < size || memSize > memoryLimit) {
    LOG_ERR("DSN", "App wants %u bytes (file %u, cap %u): out of range", static_cast<unsigned>(memSize),
            static_cast<unsigned>(size), static_cast<unsigned>(memoryLimit));
    file.close();
    return false;
  }
  if (!psramHeapAvailable() && (ESP.getFreeHeap() < memSize + 40000 || ESP.getMaxAllocHeap() < memSize)) {
    LOG_ERR("DSN", "Insufficient guest memory headroom");
    file.close();
    return false;
  }
  memory = psramHeapAvailable() ? makePsramByteBufferNoThrow(memSize)
                                : makeHeapByteBufferNoThrow(memSize);  // > ~4 KB -> PSRAM on an S3
  if (!memory) {
    LOG_ERR("DSN", "OOM: %u bytes of app memory", static_cast<unsigned>(memSize));
    file.close();
    return false;
  }
  LOG_INF("DSN", "Guest memory: %u bytes pool=%s, internal free=%u max_block=%u", static_cast<unsigned>(memSize),
          memoryPoolName(byteBufferPool(memory.get())), static_cast<unsigned>(ESP.getFreeHeap()),
          static_cast<unsigned>(ESP.getMaxAllocHeap()));
  if (!file.seek(0) || file.read(memory.get(), size) != static_cast<int>(size)) {
    LOG_ERR("DSN", "Unreadable app: %s", appPath.c_str());
    file.close();
    return false;
  }
  file.close();
  if (!host.load(memory.get(), static_cast<uint32_t>(size), memSize)) {
    LOG_ERR("DSN", "Not a valid dessen app: %s", appPath.c_str());
    return false;
  }
  host.setRandom(esp_random);
  host.setPsram(psramHeapAvailable());
  // appDir = the plugin folder; appName = its basename. These scope the app's
  // device id and key store.
  const size_t slash = appPath.find_last_of('/');
  const std::string appDir = slash == std::string::npos ? "/" : appPath.substr(0, slash);
  const size_t nameSlash = appDir.find_last_of('/');
  const std::string appName = nameSlash == std::string::npos ? appDir : appDir.substr(nameSlash + 1);
  services = makeUniqueNoThrow<CrosspointServices>(appName, appDir);
  if (!services || !services->ready()) {
    LOG_ERR("DSN", "OOM: services");
    return false;
  }
  services->setHintContext(&renderer, &mappedInput);
  host.setServices(services.get());
  return true;
}

void DessenAppActivity::onEnter() {
  Activity::onEnter();
  {
    RenderLock lock;
    if (!psramHeapAvailable()) {
      if (auto* fcm = renderer.getFontCacheManager()) fcm->releaseSdFontCaches();
      LOG_INF("DSN", "Guest allocation headroom: free=%u max_block=%u", static_cast<unsigned>(ESP.getFreeHeap()),
              static_cast<unsigned>(ESP.getMaxAllocHeap()));
    }
    if (loadApp()) {
      loaded = true;
      requestUpdate();
      return;
    }
  }
  leaveApp();
}

void DessenAppActivity::releaseGuest() {
  loaded = false;
  savedFrame.reset();
  frameStored = false;
  host.setServices(nullptr);
  services.reset();
  memory.reset();
}

void DessenAppActivity::onExit() {
  releaseGuest();
  Activity::onExit();
}

void DessenAppActivity::leaveApp(const bool home) {
  {
    RenderLock lock;  // render() also stores/restores this frame
    releaseGuest();   // Home/reader allocations must not coexist with the guest.
  }
  if (homeLauncher) {
    activityManager.goHome(HomeMenuItem::NONE, HalDisplay::FAST_REFRESH, /*forceDefaultHome=*/true);
  } else if (home) {
    onGoHome();
  } else if (fromCatalog && SETTINGS.pluginsEnabled) {
    if (!activityManager.goToPlugins()) onGoHome();
  } else {
    finish();
  }
}

bool DessenAppActivity::handleHomeGesture() {
  // A home-launcher app IS the home screen, so the Home button does nothing
  // (like pressing Home on the built-in Home) instead of dropping to the default
  // home. The escape hatches are a long Back press and a top-left header long-press (see loop()).
  // A normal plugin app still returns false so the Home gesture exits it.
  return homeLauncher;
}

bool DessenAppActivity::storeOverlayFrame() {
  // Keep working memory available for native screens and radio services.
  if (!savedFrame) {
    constexpr size_t reserve = 40000;
    if (!psramHeapAvailable() &&
        (ESP.getFreeHeap() < renderer.getBufferSize() + reserve || ESP.getMaxAllocHeap() < 8000))
      return false;
    savedFrame = psramHeapAvailable() ? makePsramByteBufferNoThrow(renderer.getBufferSize())
                                      : makeHeapByteBufferNoThrow(renderer.getBufferSize());
  }
  if (!savedFrame) return false;
  memcpy(savedFrame.get(), renderer.getFrameBuffer(), renderer.getBufferSize());
  return true;
}

void DessenAppActivity::openKeyboard() {
  {
    RenderLock lock;
    // Button-only boards do not need a permanent backup for touch overlays.
    // A keyboard is an explicit native screen, so take a best-effort snapshot here.
    if (!frameStored) frameStored = storeOverlayFrame();
    if (!frameStored) {
      services->cancelText();
      requestUpdate();
      return;
    }
  }
  // The argument types another screen already instantiates this with, so the
  // firmware carries one copy of it.
  const char* prompt = services->keyboardPrompt().c_str();
  auto kbd = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, prompt);
  if (!kbd) {
    RenderLock lock;
    services->cancelText();
    requestUpdate();
    return;
  }
  startActivityForResult(std::move(kbd), [this](const ActivityResult& result) {
    RenderLock lock;
    if (result.isCancelled || !std::holds_alternative<KeyboardResult>(result.data)) {
      services->cancelText();
    } else {
      services->deliverText(std::get<KeyboardResult>(result.data).text.c_str());
    }
    requestUpdate();
  });
}

void DessenAppActivity::loop() {
  if (!loaded) return;
  if (!SETTINGS.pluginsEnabled ||
      (mappedInput.isPressed(MappedInputManager::Button::Back) && mappedInput.getHeldTime() >= FORCE_QUIT_HOLD_MS)) {
    LOG_INF("DSN", "Force quit: %s", appPath.c_str());
    leaveApp();
    return;
  }

  fui::InputSnapshot snap = touchSnapshotFrom(mappedInput);
  // Escape hatch for a home launcher (where the Home button is a no-op): a
  // press-and-hold in the top-left header "back" area leaves to the default
  // home. A swipe would clash with the app's own paging, so use a long-press
  // on the spot a header back button lives. touchX/Y are panel coordinates;
  // the safe-area origin is the app's (0,0).
  if (homeLauncher && snap.longPress) {
    const fui::DeviceContext dev = uiTarget.deviceContext();
    const int ox = dev.safeRect().x, oy = dev.safeRect().y;
    if (snap.touchX >= ox && snap.touchX < ox + 88 && snap.touchY >= oy && snap.touchY < oy + 72) {
      leaveApp();
      return;
    }
  }
  using Button = MappedInputManager::Button;
  using SwipeDir = MappedInputManager::SwipeDir;
  snap.confirm = mappedInput.wasReleased(Button::Confirm);
  snap.back = mappedInput.wasReleased(Button::Back);
  const bool left = mappedInput.wasReleased(Button::Left);
  const bool right = mappedInput.wasReleased(Button::Right);
  snap.prev = left || mappedInput.wasReleased(Button::Up);
  snap.next = right || mappedInput.wasReleased(Button::Down);
  // Touch swipes are their own events (distinct from the buttons), so an app can
  // use the page keys to move a selection AND a swipe to scroll. Clear the
  // release so the swipe is never also read as a tap on what it passed over.
  const SwipeDir swipe = mappedInput.wasSwipe();
  dessen::FreeInkHost::Swipe appSwipe = dessen::FreeInkHost::SwipeNone;
  if (swipe != SwipeDir::None) {
    snap.touchReleased = false;  // never also read the swipe as a tap on what it passed over
    snap.touchX = -1;
    appSwipe = swipe == SwipeDir::Up     ? dessen::FreeInkHost::SwipeUp
               : swipe == SwipeDir::Down ? dessen::FreeInkHost::SwipeDown
               : swipe == SwipeDir::Left ? dessen::FreeInkHost::SwipeLeft
                                         : dessen::FreeInkHost::SwipeRight;
  }

  dessen::State state;
  bool deliver = false, home = false;
  {
    RenderLock lock;
    state = host.state();
    if (snap.touchReleased && services->isBackTap(snap.touchX, snap.touchY)) {
      snap.back = true;
      snap.touchReleased = false;
    }
    if (state == dessen::State::Busy) {
      if (services->wantsKeyboard()) {
        lock.unlock();
        openKeyboard();
        return;
      }
      if (frameStored && services->needsNetworkHeap()) {
        savedFrame.reset();
        frameStored = false;
      }
      // Blocking work uses the loop stack. Keep the render task out of poll().
      if (services->serviceAsyncWork()) requestUpdate();
      // Home stopped a download: leave as Home does (a launcher is home already).
      home = services->takeHome() && !homeLauncher;
      if (!home) return;
    }
    // The Back that stopped a download, now the app waits: it does what Back does.
    if (state == dessen::State::Waiting && services->takeBack()) snap.back = true;
    deliver = state == dessen::State::Waiting && (hasEvent(snap) || appSwipe != dessen::FreeInkHost::SwipeNone);
    if (deliver) {
      pendingInput = snap;
      pendingSwipe = appSwipe;
      // Both key pairs arrive as prev/next; tell the app which pair it was. The
      // step that takes pendingInput consumes the mark.
      if (snap.prev ? left : right) host.markSideways();
    }
  }

  if (home) {
    leaveApp(true);
    return;
  }

  // A launcher/home app asked to open a firmware screen and end. goTo*/goHome
  // replace this activity, so there is nothing to finish afterwards.
  if (state == dessen::State::Launch) {
    // The VM publishes launch state under RenderLock. Its path and destination
    // are stored on the host object (not in guest memory), so we can release
    // every guest allocation before constructing the native destination.
    {
      RenderLock lock;
      releaseGuest();
    }
    switch (host.launch()) {
      case dessen::Launch::Reader:
        if (!dessenpath::allowed(host.launchPath(), "", false, DSN_BOOK_PATH_MAX) ||
            !Storage.exists(host.launchPath()) || !activityManager.goToReader(host.launchPath()))
          leaveApp();
        break;
      case dessen::Launch::App: {
        // A home launcher (or any app) opening another dessen app as a shortcut.
        // Replace this activity like open_book does: when the opened app exits,
        // the stack empties and goHome() re-runs the launcher.
        std::string target = host.launchPath();
        auto app = isInstalledDessenApp(target, false)
                       ? makeUniqueNoThrow<DessenAppActivity>(renderer, mappedInput, std::move(target))
                       : nullptr;
        if (app)
          activityManager.replaceActivity(std::move(app));
        else
          leaveApp();  // missing binary / OOM: fall back home
        break;
      }
      case dessen::Launch::Settings:
        if (!activityManager.goToSettings()) leaveApp();
        break;
      case dessen::Launch::Browser:
        if (!activityManager.goToFileBrowser()) leaveApp();
        break;
      case dessen::Launch::Home: {
        // open_home(dest): open the destination directly, the same way the home
        // menu does. goHome(item) only lands on the home menu with the item
        // highlighted, which reads as "back to the default home".
        switch (host.launchHomeDest()) {
          case DSN_HOME_SETTINGS:
            if (!activityManager.goToSettings()) leaveApp();
            break;
          case DSN_HOME_LIBRARY:
            if (!activityManager.goToLibrary()) leaveApp();
            break;
          case DSN_HOME_PLUGINS:
            if (!activityManager.goToPlugins()) leaveApp();
            break;
          case DSN_HOME_OPDS:
            if (!activityManager.goToBrowser()) leaveApp();
            break;
          case DSN_HOME_TRANSFER:
            if (!activityManager.goToFileTransfer()) leaveApp();
            break;
          case DSN_HOME_FILES:
          default:
            if (!activityManager.goToFileBrowser()) leaveApp();
            break;
        }
        break;
      }
      default:
        leaveApp();
        break;
    }
    return;
  }

  if (state == dessen::State::Exited || state == dessen::State::Faulted) {
    if (state == dessen::State::Faulted) {
      LOG_ERR("DSN", "App fault at 0x%08x (pc 0x%08x): %s", static_cast<unsigned>(host.vm().fault_addr),
              static_cast<unsigned>(host.vm().pc), appPath.c_str());
    }
    leaveApp();
    return;
  }
  if (deliver || state == dessen::State::Running) requestUpdate();
}

void DessenAppActivity::showFrame() {
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  // Entering a launcher from reader grayscale requires a clean physical frame.
  renderer.displayBuffer(firstRefresh ? HalDisplay::FULL_REFRESH : HalDisplay::FAST_REFRESH);
  firstRefresh = false;
#else
  renderer.displayBuffer();
#endif
  // Touch overlays retain an app-owned snapshot, separate from renderer AA storage.
  if (mappedInput.hasTouch()) frameStored = storeOverlayFrame();
}

void DessenAppActivity::render(RenderLock&&) {
  if (!services || host.state() == dessen::State::Launch) return;
  // Carries the board's bezel insets for the current rotation; the app draws inside them.
  const fui::DeviceContext device = uiTarget.deviceContext();
  bool drew = false;
  dessen::State state = dessen::State::Running;
  for (int i = 0; i < MAX_STEPS_PER_RENDER; i++) {
    state = host.step(uiTarget, device, pendingInput, pendingSwipe, STEP_BUDGET);
    pendingInput = fui::InputSnapshot{};
    pendingSwipe = dessen::FreeInkHost::SwipeNone;
    // The Back that stopped a download comes next: the screen it leads to is
    // the one shown, with one refresh; a frame before it is held back.
    if (host.takeRefreshRequest()) {
      frameHeld = services->backPending();
      if (!frameHeld) showFrame();
      drew = true;
    }
    if (state != dessen::State::Running) break;  // still running: loop() asks for another pass
  }
  // That Back drew nothing and the app waits: the frame held for it is shown.
  if (frameHeld && !services->backPending() && state == dessen::State::Waiting) {
    frameHeld = false;
    showFrame();
    drew = true;
  }
  // The app's back button, as these steps left it, for loop() to read taps
  // against; put back on every pass, as a firmware screen pushed over the
  // app (keyboard, frontlight) clears it, and the parked app cannot redo it.

  // We were re-rendered with no new frame of our own while the app is parked —
  // i.e. a system overlay (the frontlight panel) popped and ActivityManager asked
  // us to repaint. The parked app can't redraw itself, so restore its last frame
  // to wipe the overlay. Gated on a parked state so long in-VM work (e.g. puzzle
  // generation, which also produces no frame) does not repaint every pass.
  if (!drew && frameStored && (state == dessen::State::Waiting || state == dessen::State::Busy)) {
    memcpy(renderer.getFrameBuffer(), savedFrame.get(), renderer.getBufferSize());
    renderer.displayBuffer();
    // Saved frame is owned by the activity and remains valid across overlays.
  }
}

#endif  // CROSSPOINT_DESSEN_APPS
