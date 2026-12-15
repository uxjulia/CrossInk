#include "CatalogActivity.h"

#include <Arduino.h>
#include <FontCacheManager.h>
#include <FreeInkUIIcon.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "activities/network/WifiSelectionActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/CatalogScreens.h"
#include "components/TouchHeaderBackButton.h"
#include "components/icons/listIcons.h"

void CatalogActivity::onEnter() {
  UiListActivity::onEnter();
  downloadRefresh_.reset();
  app.on(ACTION_SEARCH, &CatalogActivity::onSearchEvent, this);
  app.on(ACTION_CANCEL, &CatalogActivity::onCancelEvent, this);
}

void CatalogActivity::onExit() {
  Activity::onExit();
  if (WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    delay(30);
#ifndef SIMULATOR
    // Clear Wi-Fi/TLS fragmentation before returning to normal reading.
    silentRestart();
#endif
    // Also runs when deep sleep suppresses the restart, or in the simulator.
    WiFi.mode(WIFI_OFF);
  }
}

bool CatalogActivity::wifiConnected() {
  return WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0);
}

void CatalogActivity::fail(const StrId message) {
  state = State::ERROR;
  errorMessage = I18N.get(message);
  requestUpdate();
}

void CatalogActivity::beginLoading() {
  state = State::LOADING;
  statusMessage = tr(STR_LOADING);
  requestUpdate(true);
}

void CatalogActivity::checkAndConnectWifi() {
  if (wifiConnected())
    startBrowse();
  else
    launchWifiSelection();
}

void CatalogActivity::launchWifiSelection() {
  auto wifi = makeUniqueNoThrow<WifiSelectionActivity>(renderer, mappedInput);
  if (!wifi) {
    LOG_ERR("CAT", "OOM: Wi-Fi selection");
    fail(StrId::STR_MEMORY_ERROR);
    return;
  }
  state = State::WIFI_SELECTION;
  requestUpdate();
  startActivityForResult(std::move(wifi), [this](const ActivityResult& result) {
    RenderLock lock;
    if (result.isCancelled)
      wifiSelectionCancelled();
    else
      startBrowse();
  });
}

void CatalogActivity::wifiSelectionCancelled() { fail(StrId::STR_CONNECTION_FAILED); }

void CatalogActivity::launchSearch() {
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_SEARCH));
  if (!keyboard) {
    LOG_ERR("CAT", "OOM: search keyboard");
    fail(StrId::STR_MEMORY_ERROR);
    return;
  }
  state = State::SEARCH_INPUT;
  requestUpdate();
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& result) {
    RenderLock lock;
    state = State::BROWSING;
    if (!result.isCancelled)
      performSearch(std::get<KeyboardResult>(result.data).text);
    else
      requestUpdate();
  });
}

void CatalogActivity::onSearchEvent(const freeink::ui::ActionEvent&, void* user) {
  auto* self = static_cast<CatalogActivity*>(user);
  if (self->state != State::BROWSING || !self->hasSearch()) return;
  self->app.clearTapFlash();
  self->launchSearch();
}

void CatalogActivity::onCancelEvent(const freeink::ui::ActionEvent&, void* user) {
  auto* self = static_cast<CatalogActivity*>(user);
  if (self->state != State::DOWNLOADING) return;
  self->app.clearTapFlash();
  self->cancelDownload = true;
}

bool CatalogActivity::handleCustomInput() {
  if (state == State::WIFI_SELECTION || state == State::SEARCH_INPUT || state == State::DOWNLOADING) return true;
  if (state == State::ERROR) {
    // Back first: a header back tap is also a screen tap, which means Retry here.
    int x = 0, y = 0;
    if ((mappedInput.wasReleased(MappedInputManager::Button::Back) ||
         TouchHeaderBackButton::wasTapped(mappedInput, renderer))) {
      onBackButton();
    } else if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) || mappedInput.wasScreenTapped(x, y)) {
      if (wifiConnected())
        retryBrowse();
      else
        launchWifiSelection();
    }
    return true;
  }
  if (state == State::CHECK_WIFI || state == State::LOADING) {
    if ((mappedInput.wasReleased(MappedInputManager::Button::Back) ||
         TouchHeaderBackButton::wasTapped(mappedInput, renderer)))
      onBackButton();
    return true;
  }
  // Previous on a searchable list's top row opens search on release. Lists
  // move on press, so latch that press instead of stepping; holding still
  // pages (navigateButtons() drops the latch when the selection moves).
  if ((mappedInput.wasPressed(MappedInputManager::Button::Up) ||
       mappedInput.wasPressed(MappedInputManager::Button::Left))) {
    searchPending = state == State::BROWSING && hasSearch() && nav.selected == 0;
    return searchPending;
  }
  if (searchPending && (mappedInput.wasReleased(MappedInputManager::Button::Up) ||
                        mappedInput.wasReleased(MappedInputManager::Button::Left))) {
    searchPending = false;
    launchSearch();
    return true;
  }
  return false;
}

void CatalogActivity::navigateButtons() {
  const int before = nav.selected;
  UiListActivity::navigateButtons();
  if (nav.selected != before) searchPending = false;
}

void CatalogActivity::beginDownload(const std::string& title) {
  downloadRefresh_.reset();
  state = State::DOWNLOADING;
  statusMessage = title;
  downloadProgress = downloadTotal = 0;
  cancelDownload = goHomeAfterCancel = false;
  requestUpdate(true);
}

void CatalogActivity::onDownloadProgress(const size_t downloaded, const size_t total) {
  RenderLock lock;
  downloadProgress = downloaded;
  downloadTotal = total;
  // Home cancels immediately; other configured actions are deferred to the
  // next main-loop pass by the transfer input pump.
  mappedInput.update();
  if ((mappedInput.wasReleased(MappedInputManager::Button::Back) ||
       TouchHeaderBackButton::wasTapped(mappedInput, renderer)))
    cancelDownload = true;
  if (mappedInput.wasHomeGesture()) cancelDownload = goHomeAfterCancel = true;
  routeTouch(mappedInput);
  const int percent = total > 0 ? static_cast<int>(static_cast<uint64_t>(downloaded) * 100 / total) : 0;
  const unsigned long now = millis();
  if (percent >= 100 || lastRenderedPercent < 0 || percent >= lastRenderedPercent + 5 ||
      now - lastProgressUpdateMs >= 5000) {
    lastRenderedPercent = percent;
    lastProgressUpdateMs = now;
    lock.unlock();
    requestUpdateAndWait();
  }
}

HttpDownloader::DownloadError CatalogActivity::downloadFile(const std::string& url, const std::string& dest,
                                                            const std::string& user, const std::string& password,
                                                            const std::vector<HttpDownloader::Header>& headers,
                                                            HttpDownloader::Transport transport) {
  {
    RenderLock lock;
    downloadProgress = downloadTotal = 0;
    lastRenderedPercent = -1;
    lastProgressUpdateMs = 0;
  }
  // Rebuildable SD-font caches can hold tens of KB the TLS session needs for
  // a multi-MB file; release them up front (they repopulate on demand) and
  // refuse to start below the floor. A doomed transfer otherwise dies
  // mid-stream with MEMORY_E, or abort()s on an interior allocation.
  {
    RenderLock lock;
    if (auto* fcm = renderer.getFontCacheManager()) fcm->releaseSdFontCaches();
  }
  // Match upstream's wolfSSL floor; the certificate-verified Hub installer
  // uses ESP HTTP and retains its existing, larger handshake reserve.
  const uint32_t minFreeHeap = transport == HttpDownloader::Transport::WOLFSSL ? 40000 : 64 * 1024;
  const uint32_t minMaxAlloc = transport == HttpDownloader::Transport::WOLFSSL ? 20000 : 32 * 1024;
  if (ESP.getFreeHeap() < minFreeHeap || ESP.getMaxAllocHeap() < minMaxAlloc) {
    LOG_ERR("CAT", "Low heap for download (%u free, %u max block)", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
    return HttpDownloader::HTTP_ERROR;
  }
  HttpDownloader::DownloadOptions options;
  options.transport = transport;
  options.stageAsPart = true;
  options.checkFreeSpace = true;
  options.headers = &headers;
  options.shouldCancel = [this] {
    onDownloadProgress(downloadProgress, downloadTotal);
    return cancelDownload;
  };
  return HttpDownloader::downloadToFile(
      url, dest, [this](size_t downloaded, size_t total) { onDownloadProgress(downloaded, total); }, &cancelDownload,
      user, password, options);
}

void CatalogActivity::finishDownload(const HttpDownloader::DownloadError result) {
  if (result == HttpDownloader::ABORTED && goHomeAfterCancel) {
    onGoHome();
  } else if (result == HttpDownloader::OK || result == HttpDownloader::ABORTED) {
    downloadFinished(result == HttpDownloader::ABORTED);
  } else {
    LOG_ERR("CAT", "Download failed: %d", static_cast<int>(result));
    fail(StrId::STR_DOWNLOAD_FAILED);
  }
}

void CatalogActivity::screenHeader(UiScreen& screen, const char* title) {
  const bool search = state == State::BROWSING && hasSearch();
  catalogScreenHeader(screen, renderer, mappedInput, target, title,
                      search ? freeink::ui::bitmapFromIcon(icon_search_32) : freeink::ui::BitmapRef{},
                      search ? ACTION_SEARCH : freeink::ui::NO_ACTION);
}

void CatalogActivity::presentFrame() {
  const bool downloading = state == State::DOWNLOADING;
  downloadRefresh_.present(renderer, HalDisplay::FAST_REFRESH, downloading ? downloadBodyTop_ : 0,
                           downloading ? downloadBodyBottom_ : 0);
}

bool CatalogActivity::buildStatusScreen(UiScreen& screen, const bool boldError, const bool showDownloadTotal) {
  switch (state) {
    case State::DOWNLOADING:
      downloadBodyTop_ = screen.body().y;
      downloadBodyBottom_ = downloadBodyTop_ + screen.body().height;
      catalogDownloadScreen(screen, statusMessage.c_str(), downloadProgress, showDownloadTotal ? downloadTotal : 0,
                            ACTION_CANCEL);
      break;
    case State::ERROR:
      if (mappedInput.hasTouch()) {
        catalogCenteredBlock(screen, {{tr(STR_ERROR_MSG), boldError}, {errorMessage.c_str()}, {tr(STR_TAP_TO_RETRY)}});
      } else {
        catalogCenteredBlock(screen, {{tr(STR_ERROR_MSG), boldError}, {errorMessage.c_str()}});
      }
      break;
    case State::CHECK_WIFI:
    case State::WIFI_SELECTION:
    case State::SEARCH_INPUT:
    case State::LOADING:
      screen.centeredText(statusMessage.c_str(), screen.theme().bodyText);
      break;
    default:
      return false;
  }
  return true;
}
