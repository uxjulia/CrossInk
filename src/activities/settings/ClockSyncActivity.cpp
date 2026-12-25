#include "ClockSyncActivity.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <I18n.h>
#include <Logging.h>
#include <TrustedTime.h>
#include <WiFi.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "SdCardFontSystem.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/DeviceUiScale.h"
#include "components/TouchHeaderBackButton.h"
#include "components/UITheme.h"
#include "fontIds.h"

void ClockSyncActivity::onEnter() {
  Activity::onEnter();
  sdFontSystem.releaseLoadedFont(renderer);
  syncedTime[0] = '\0';
  state = SYNCING;

  if (WiFi.status() == WL_CONNECTED) {
    requestUpdate();
    return;
  }

  shouldTearDownWifiOnExit = true;
  launchWifiSelection();
}

void ClockSyncActivity::onExit() {
  Activity::onExit();

  if (shouldTearDownWifiOnExit && WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    delay(30);
    WiFi.mode(WIFI_OFF);
  }
}

void ClockSyncActivity::launchWifiSelection() {
  LOG_INF("CLK", "Manual sync requested without WiFi, launching WiFi selection");
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) { onWifiSelectionComplete(!result.isCancelled); });
}

void ClockSyncActivity::onWifiSelectionComplete(const bool connected) {
  if (!connected) {
    LOG_INF("CLK", "WiFi selection cancelled before manual clock sync");
    finish();
    return;
  }

  state = SYNCING;
  requestUpdate();
}

void ClockSyncActivity::runSync() {
  if (WiFi.status() != WL_CONNECTED) {
    LOG_INF("CLK", "Manual sync requested but WiFi is not connected after selection");
    state = NO_WIFI;
    requestUpdate();
    return;
  }

  const bool ok = halClock.syncFromNTP();
  trustedtime::note();
  trustedtime::startSync();
  if (!ok) {
    state = FAILED;
    requestUpdate();
    return;
  }

  // Mark as synced so the auto-sync hook stops firing on future WiFi connects.
  SETTINGS.clockHasBeenSynced = 1;
  SETTINGS.clockDateHasBeenSynced = 1;
  SETTINGS.saveToFile();

  // Read the freshly synced time back for the user-facing confirmation.
  char buf[9];
  if (halClock.formatTime(buf, sizeof(buf), SETTINGS.clockUtcOffsetQ, SETTINGS.clockFormat == 1)) {
    snprintf(syncedTime, sizeof(syncedTime), "%s", buf);
  }
  state = SUCCESS;
  requestUpdate();
}

void ClockSyncActivity::loop() {
  if (state == SYNCING) {
    // First-tick: render the "Syncing..." screen, then perform the (blocking) sync.
    // requestUpdateAndWait below forces the render before we block on WiFi.
    requestUpdateAndWait();
    runSync();
    return;
  }

  if (TouchHeaderBackButton::wasTapped(mappedInput, renderer)) {
    finish();
    return;
  }

  int x = 0;
  int y = 0;
  if (mappedInput.wasPressed(MappedInputManager::Button::Back) || mappedInput.wasScreenTapped(x, y)) {
    finish();
  }
}

void ClockSyncActivity::render(RenderLock&&) {
  auto& theme = UITheme::getInstance();
  const bool touch = mappedInput.hasTouchHardware();
  const bool showHints = state != SYNCING;

  renderer.clearScreen();

  const Rect header = TouchHeaderBackButton::headerRect(renderer, mappedInput);
  if (touch) {
    TouchHeaderBackButton::draw(renderer, header, tr(STR_CLOCK_SYNC_NOW), false);
  } else {
    GUI.drawHeader(renderer, header, tr(STR_CLOCK_SYNC_NOW));
  }

  const char* title = tr(STR_SYNCING_TIME);
  const char* detail = "";
  char timeLine[96];
  switch (state) {
    case SYNCING:
      break;
    case SUCCESS:
      title = tr(STR_CLOCK_SYNCED);
      if (syncedTime[0] != '\0') {
        snprintf(timeLine, sizeof(timeLine), "%s %s", tr(STR_CURRENT_TIME), syncedTime);
        detail = timeLine;
      }
      break;
    case NO_WIFI:
      title = tr(STR_CLOCK_SYNC_NO_WIFI);
      detail = tr(STR_CLOCK_SYNC_NO_WIFI_HINT);
      break;
    case FAILED:
      title = tr(STR_SYNC_FAILED_MSG);
      detail = tr(STR_CHECK_SERIAL_OUTPUT);
      break;
  }

  auto area = theme.getScreenSafeArea(renderer, showHints && !touch);
  const auto& metrics = theme.getMetrics();
  const int padding = std::min(metrics.headerSidePadding, area.width / 2);
  area.x += padding;
  area.width -= 2 * padding;
  const int minY = std::max(area.y, header.y + header.height + metrics.verticalSpacing);
  const int bottom = area.y + area.height;
  if (area.width > 0 && bottom > minY) {
    const auto titleStyle = showHints ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    const auto titles = renderer.wrappedText(UI_12_FONT_ID, title, area.width, 2, titleStyle);
    const auto details =
        *detail ? renderer.wrappedText(UI_10_FONT_ID, detail, area.width, 2) : std::vector<std::string>{};
    const int titleHeight = renderer.getLineHeight(UI_12_FONT_ID);
    const int detailHeight = renderer.getLineHeight(UI_10_FONT_ID);
    const int gap = details.empty() ? 0 : device_ui::pixels(10);
    const int blockHeight =
        static_cast<int>(titles.size()) * titleHeight + gap + static_cast<int>(details.size()) * detailHeight;
    // The UI font slots are device-scaled. Use measured line heights rather
    // than fixed offsets so the message and detail cannot run into one another.
    const int center = area.y + area.height / 2;
    int y = std::clamp(center - blockHeight / 2, minY, std::max(minY, bottom - blockHeight));
    for (const auto& line : titles) {
      UITheme::drawCenteredText(renderer, area, UI_12_FONT_ID, y, line.c_str(), true, titleStyle);
      y += titleHeight;
    }
    y += gap;
    for (const auto& line : details) {
      UITheme::drawCenteredText(renderer, area, UI_10_FONT_ID, y, line.c_str());
      y += detailHeight;
    }
  }

  if (showHints) {
    const auto labels = mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }

  renderer.displayBuffer(screenTransitionRefresh.modeFor(static_cast<uint8_t>(state)));
}
