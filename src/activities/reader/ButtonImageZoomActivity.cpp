#include "ButtonImageZoomActivity.h"

#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <MemoryBudget.h>

#include "CrossPointSettings.h"
#include "DeviceCapabilities.h"
#include "MappedInputManager.h"
#include "activities/util/ImageViewerGrayscale.h"
#include "components/UITheme.h"
#include "fontIds.h"

void ButtonImageZoomActivity::onEnter() {
  Activity::onEnter();
  fit = ImageZoomGeometry::fit({image.getWidth(), image.getHeight()},
                               {renderer.getScreenWidth(), renderer.getScreenHeight()});
  setLevel(FIRST_ZOOM);
  requestUpdate();
}

void ButtonImageZoomActivity::setLevel(int level) {
  const auto next = ImageZoomGeometry::scaled(fit, level * 100);
  const int w = renderer.getScreenWidth(), h = renderer.getScreenHeight();
  x = size.width ? ImageZoomGeometry::zoomOrigin(x, size.width, next.width, w, w / 2) : (w - next.width) / 2;
  y = size.height ? ImageZoomGeometry::zoomOrigin(y, size.height, next.height, h, h / 2) : (h - next.height) / 2;
  size = next;
  zoom = level;
  cachePath.clear();
}

void ButtonImageZoomActivity::loop() {
  using Button = MappedInputManager::Button;
  const bool back = mappedInput.wasReleased(Button::Back);
  const bool closer = mappedInput.wasReleased(Button::Confirm);
  const int dx = mappedInput.wasReleased(Button::Left) ? -1 : mappedInput.wasReleased(Button::Right) ? 1 : 0;
  const int dy = mappedInput.wasReleased(Button::Up) ? -1 : mappedInput.wasReleased(Button::Down) ? 1 : 0;
  if (!back && !closer && !dx && !dy) return;
  RenderLock lock(*this);
  if (back && zoom <= FIRST_ZOOM) {
    lock.unlock();
    finish();
    return;
  }
  if (back || closer) {
    if (!back && zoom >= maxZoom) return;
    setLevel(zoom + (back ? -1 : 1));
  } else {
    const int w = renderer.getScreenWidth(), h = renderer.getScreenHeight();
    const auto next = ImageZoomGeometry::panByButton({x, y}, size, {w, h}, zoom, dx, dy);
    if (next.x == x && next.y == y) return;
    x = next.x;
    y = next.y;
  }
  requestUpdate();
}

bool ButtonImageZoomActivity::prepareLevel() {
  if (!cachePath.empty()) return true;
  const auto& source = image.getImagePath();
  char suffix[32];
  snprintf(suffix, sizeof(suffix), "_zoom_%dx%d.pxc", size.width, size.height);
  auto path = source.substr(0, source.rfind('.')) + suffix;
  if (!Storage.exists(path.c_str())) GUI.drawPopup(renderer, tr(STR_LOADING));
  MemoryBudget::logEpubHeapPools("image zoom SD");
  if (!image.prepareZoomCache(renderer, path, size.width, size.height)) return false;
  cachePath = std::move(path);
  return true;
}

void ButtonImageZoomActivity::drawHints() const {
  const int w = renderer.getScreenWidth();
  const bool verticalOnly = size.width <= w;
  const bool horizontalOnly = size.height <= renderer.getScreenHeight();
  const auto back =
      zoom > FIRST_ZOOM ? MappedInputManager::Label(tr(STR_ZOOM_OUT)) : mappedInput.withBackArrow(tr(STR_BACK));
  const auto labels = mappedInput.mapLabels(back, zoom < maxZoom ? tr(STR_ZOOM_IN) : nullptr,
                                            verticalOnly ? tr(STR_MOVE_UP) : tr(STR_MOVE_LEFT),
                                            verticalOnly ? tr(STR_MOVE_DOWN) : tr(STR_MOVE_RIGHT));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  const bool swap = mappedInput.isSideButtonSwapActive();
  const auto orientation = renderer.getOrientation();
  renderer.setOrientation(GfxRenderer::Portrait);
  // Both themes draw side hints as outlines over the existing framebuffer.
  const int band = UITheme::getInstance().getMetrics().sideButtonHintsWidth + UITheme::SIDE_BUTTON_HINT_MARGIN;
  const int right = UITheme::getHintSafeX(renderer, renderer.getScreenWidth() - band, band);
  if (deviceHasEdgeSideButtons(gpio)) {
    renderer.fillRect(UITheme::getHintSafeX(renderer, 0, band), 155, band, 80, false);
    renderer.fillRect(right, 155, band, 80, false);
  } else {
    renderer.fillRect(right, 345, band, 161, false);
  }
  const char* up = horizontalOnly ? tr(STR_MOVE_LEFT) : tr(STR_MOVE_UP);
  const char* down = horizontalOnly ? tr(STR_MOVE_RIGHT) : tr(STR_MOVE_DOWN);
  GUI.drawSideButtonHints(renderer, swap ? down : up, swap ? up : down);
  renderer.setOrientation(orientation);
  char badge[8];
  snprintf(badge, sizeof(badge), "%dx", zoom);
  const int width = renderer.getTextWidth(UI_10_FONT_ID, badge) + 12;
  renderer.fillRect(w - width - 4, 4, width, renderer.getLineHeight(UI_10_FONT_ID) + 6, false);
  renderer.drawText(UI_10_FONT_ID, w - width + 2, 7, badge, true);
}

void ButtonImageZoomActivity::render(RenderLock&&) {
  renderer.setRenderMode(GfxRenderer::BW);
  const auto draw = [&](bool grayscale, bool completeFrame) {
    if (!ImageBlock::drawZoomCache(renderer, cachePath, x, y, size.width, size.height, grayscale)) return false;
    if (renderer.getRenderMode() == GfxRenderer::BW) renderer.preserveImagePolarity(x, y, size.width, size.height);
    if (completeFrame) drawHints();
    return true;
  };
  while (zoom > 1) {
    if (prepareLevel() && renderImageViewerGrayscale(renderer, draw, HalDisplay::HALF_REFRESH, SETTINGS.imageGrayscale))
      return;
    LOG_ERR("ZOOM", "Cannot display level %d", zoom);
    maxZoom = zoom - 1;
    setLevel(maxZoom);
  }
  // A full card or a fragmented heap may prevent even a 2x copy. Fit the
  // original directly without touching its normal page cache.
  renderer.setRenderMode(GfxRenderer::BW);
  renderer.clearScreen();
  if (image.drawFittedImage(renderer, x, y, size.width, size.height)) {
    renderer.preserveImagePolarity(x, y, size.width, size.height);
  } else {
    renderer.clearScreen();
    renderer.drawCenteredText(UI_10_FONT_ID, renderer.getScreenHeight() / 2, tr(STR_IMAGE_ZOOM_FAILED));
  }
  const auto labels = mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), nullptr, nullptr, nullptr);
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.cleanupGrayscaleWithFrameBuffer();
  renderer.displayBuffer(HalDisplay::HALF_REFRESH);
}
