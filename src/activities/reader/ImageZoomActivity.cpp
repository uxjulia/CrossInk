#include "ImageZoomActivity.h"

#if CROSSINK_APP_CAP_TOUCH
#include <Epub/converters/ImageToFramebufferDecoder.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <MemoryBudget.h>

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "activities/util/ImageViewerGrayscale.h"
#include "components/UITheme.h"

void ImageZoomActivity::onEnter() {
  Activity::onEnter();
  mappedInput.setReaderTouchscreenOverride(true);
  requestUpdate();
}

void ImageZoomActivity::onExit() {
  mappedInput.setReaderTouchscreenOverride(false);
  Activity::onExit();
}

bool ImageZoomActivity::blocksGlobalInput() const {
  int x = 0;
  int y = 0;
  int x2 = 0;
  int y2 = 0;
  if (pinching || mappedInput.getTwoFingerTouch(x, y, x2, y2)) return true;
  return zoomPercent > 100 && (mappedInput.isScreenTouchHeld(x, y) || mappedInput.wasScreenTouchReleased());
}

void ImageZoomActivity::loop() {
  if (failed) {
    finish();
    return;
  }

  const bool zoomed = zoomPercent > 100;
  // At full-screen size a left-edge swipe is Back; in a zoomed image it is a pan.
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) && !(zoomed && mappedInput.wasLeftEdgeGesture())) {
    finish();
    return;
  }

  int x = 0;
  int y = 0;
  int x2 = 0;
  int y2 = 0;
  if (mappedInput.getTwoFingerTouch(x, y, x2, y2)) {
    pinchTo(x, y, x2, y2);
    return;
  }
  if (pinching) {
    pinchTracking = false;
    if (mappedInput.wasScreenTouchReleased() || millis() - pinchSeenMs >= PINCH_END_MS) endPinch();
    return;
  }

  if (!dragging && mappedInput.wasScreenTapped(x, y)) {
    touching = false;
    {
      RenderLock lock(*this);
      tapX = x;
      tapY = y;
      originChosen = false;
      zoomPercent = fitOnNextTap ? 100 : ImageZoomGeometry::nextZoom(zoomPercent);
      fitOnNextTap = false;
    }
    requestUpdate();
    return;
  }
  if (!zoomed) return;

  if (mappedInput.isScreenTouchHeld(x, y)) {
    if (!touching) {
      touching = true;
      touchStartX = pannedToX = x;
      touchStartY = pannedToY = y;
    }
    touchX = x;
    touchY = y;
    if (!dragging && std::abs(x - touchStartX) < DRAG_SLOP_PX && std::abs(y - touchStartY) < DRAG_SLOP_PX) return;
    dragging = true;
    // The panel is slower than the finger: skip positions until the previous frame is done.
    RenderLock lock(*this, RenderLock::Mode::Try);
    if (lock.ownsLock()) panTo(x, y);
    return;
  }

  touching = false;
  if (!dragging) return;
  RenderLock lock(*this);
  panTo(touchX, touchY);
  dragging = false;
  requestUpdate();  // replace the last black-and-white frame with grayscale
}

void ImageZoomActivity::panTo(const int x, const int y) {
  const int newX = ImageZoomGeometry::clampOrigin(originX + x - pannedToX, size.width, renderer.getScreenWidth());
  const int newY = ImageZoomGeometry::clampOrigin(originY + y - pannedToY, size.height, renderer.getScreenHeight());
  pannedToX = x;
  pannedToY = y;
  if (newX == originX && newY == originY) return;
  originX = newX;
  originY = newY;
  requestUpdate();
}

void ImageZoomActivity::pinchTo(const int x1, const int y1, const int x2, const int y2) {
  pinchSeenMs = millis();
  // The contact belongs to the viewer from here on: it must not end as a tap, a drag or a global two-finger gesture.
  if (!pinching) mappedInput.suppressCurrentTouchContact();

  // Keep the final sample even when the display task is busy.
  lastCenterX = (x1 + x2) / 2;
  lastCenterY = (y1 + y2) / 2;
  lastDistance = static_cast<int>(std::hypot(x2 - x1, y2 - y1));
  RenderLock lock(*this, RenderLock::Mode::Try);
  if (!lock.ownsLock() || loadedPercent == 0) return;

  if (!pinchTracking) {
    if (!pinching) {
      previewPercent = loadedPercent;
      previewX = originX;
      previewY = originY;
      touching = false;
      dragging = false;
      pinching = true;
    }
    // Also after a finger was lost for a moment: carry on from the size on screen.
    pinchTracking = true;
    pinchStart = {lastDistance, previewPercent, lastCenterX, lastCenterY, previewX, previewY};
    return;
  }

  updatePreview();
}

void ImageZoomActivity::updatePreview() {
  const int percent =
      ImageZoomGeometry::pinchPercent(pinchStart.percent, pinchStart.distance, lastDistance, MAX_ZOOM_PERCENT);
  const ImageZoomGeometry::Size startSize = ImageZoomGeometry::scaled(fitSize, pinchStart.percent);
  const ImageZoomGeometry::Size newSize = ImageZoomGeometry::scaled(fitSize, percent);
  const int newX = ImageZoomGeometry::pinchOrigin(pinchStart.originX, startSize.width, pinchStart.centerX,
                                                  newSize.width, lastCenterX, renderer.getScreenWidth());
  const int newY = ImageZoomGeometry::pinchOrigin(pinchStart.originY, startSize.height, pinchStart.centerY,
                                                  newSize.height, lastCenterY, renderer.getScreenHeight());
  if (percent == previewPercent && newX == previewX && newY == previewY) return;
  previewPercent = percent;
  previewX = newX;
  previewY = newY;
  requestUpdate();
}

void ImageZoomActivity::endPinch() {
  RenderLock lock(*this);
  updatePreview();
  pinching = false;
  pinchTracking = false;
  // Snap small deviations back to fit.
  const int percent = previewPercent < 100 + MIN_ZOOM_CHANGE_PERCENT ? 100 : previewPercent;
  if (std::abs(percent - loadedPercent) >= MIN_ZOOM_CHANGE_PERCENT) {
    fitOnNextTap = false;
    zoomPercent = percent;
    originChosen = true;
    tapX = lastCenterX;
    tapY = lastCenterY;
  } else {
    originX = ImageZoomGeometry::clampOrigin(previewX, size.width, renderer.getScreenWidth());
    originY = ImageZoomGeometry::clampOrigin(previewY, size.height, renderer.getScreenHeight());
  }
  requestUpdate();  // replace the preview with the image at its new size
}

bool ImageZoomActivity::loadZoom() {
  // After a pinch the preview is on screen and stays there while the image is decoded.
  if (!originChosen) GUI.drawPopup(renderer, tr(STR_LOADING));

  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();
  if (fitSize.width == 0) {
    ImageDimensions source{};
    if (!image.getSourceDimensions(source)) return false;
    fitSize = ImageZoomGeometry::fit({source.width, source.height}, {screenWidth, screenHeight});
    if (fitSize.width == 0) return false;
  }

  panelImage.reset();
  previewAttempted = false;
  const auto requested = ImageZoomGeometry::scaled(fitSize, zoomPercent);
  auto newSize = requested;
  HeapByteBuffer next;
  size_t bytes;
  while (true) {
    bytes = static_cast<size_t>((newSize.width + 3) / 4) * newSize.height;
    if (MemoryBudget::canAllocatePsram(bytes + MemoryBudget::JPEG_DECODER_APPROX_BYTES))
      next = makePsramByteBufferNoThrow(bytes);
    if (next) break;
    LOG_ERR("ZOOM", "Could not allocate %u bytes", static_cast<unsigned>(bytes));
    const int lower = zoomPercent > 300 ? 300 : 200;
    if (zoomPercent <= 200 || lower <= loadedPercent) return false;
    zoomPercent = lower;
    newSize = ImageZoomGeometry::scaled(fitSize, lower);
  }
  memset(next.get(), 0xFF, bytes);
  if (!image.decodePixels(renderer, newSize.width, newSize.height, next.get(), bytes)) {
    LOG_ERR("ZOOM", "Decode failed at %dx%d", newSize.width, newSize.height);
    return false;
  }
  pixels = std::move(next);
  MemoryBudget::logEpubHeapPools("image zoom");
  if (originChosen) {
    originX = ImageZoomGeometry::zoomOrigin(previewX, requested.width, newSize.width, screenWidth, tapX);
    originY = ImageZoomGeometry::zoomOrigin(previewY, requested.height, newSize.height, screenHeight, tapY);
    originChosen = false;
  } else {
    originX = ImageZoomGeometry::zoomOrigin(originX, size.width, newSize.width, screenWidth, tapX);
    originY = ImageZoomGeometry::zoomOrigin(originY, size.height, newSize.height, screenHeight, tapY);
  }
  size = newSize;
  loadedPercent = zoomPercent;

  return true;
}

bool ImageZoomActivity::buildPanelImage() {
  const ImageZoomGeometry::Size panel{renderer.getDisplayWidth(), renderer.getDisplayHeight()};
  const int rotation = renderer.getOrientation();
  panelImageSize = ImageZoomGeometry::panelPlacement(rotation, size, 0, 0, panel).size;
  const int stride = (panelImageSize.width + 7) / 8;
  const size_t bytes = static_cast<size_t>(stride) * panelImageSize.height;
  if (MemoryBudget::canAllocatePsram(bytes)) panelImage = makePsramByteBufferNoThrow(bytes);
  if (!panelImage) return false;

  // Draw the image one screen at a time with the ordinary dithered path and keep each screen. Steps of whole dither
  // patterns (16 px) keep the pattern continuous across the seams.
  const int stepX = renderer.getScreenWidth() & ~15;
  const int stepY = renderer.getScreenHeight() & ~15;
  renderer.setRenderMode(GfxRenderer::BW);
  for (int top = 0; top < size.height; top += stepY) {
    for (int left = 0; left < size.width; left += stepX) {
      renderer.clearScreen();
      ImageBlock::drawPixels(renderer, pixels.get(), size.width, size.height, -left, -top, false);
      renderer.preserveImagePolarity(-left, -top, size.width, size.height);
      const auto at = ImageZoomGeometry::panelPlacement(rotation, size, -left, -top, panel);
      ImageZoomGeometry::blitBits(panelImage.get(), stride, panelImageSize, renderer.getFrameBuffer(),
                                  renderer.getDisplayWidthBytes(), panel, -at.x, -at.y);
    }
  }
  return true;
}

void ImageZoomActivity::render(RenderLock&&) {
  if (failed) return;
  if (loadedPercent != zoomPercent && !loadZoom()) {
    originChosen = false;
    if (!pixels) {
      GUI.drawPopup(renderer, tr(STR_PAGE_LOAD_ERROR));
      failed = true;
      return;
    }
    // A failed enlargement must not trap single-touch readers retrying it forever.
    fitOnNextTap = loadedPercent > 100;
    zoomPercent = loadedPercent;
  }

  const ImageZoomGeometry::Size panel{renderer.getDisplayWidth(), renderer.getDisplayHeight()};
  if ((pinching || dragging) && !previewAttempted) {
    previewAttempted = true;
    if (!buildPanelImage()) LOG_ERR("ZOOM", "Preview unavailable");
  }
  if (pinching) {
    // Stretch the dithered copy to the size the fingers ask for. It is rough; the image is decoded at that size
    // when the fingers lift. Without the copy there is no preview, and the pinch still applies.
    if (!panelImage) return;
    renderer.setRenderMode(GfxRenderer::BW);
    renderer.clearScreen();
    const auto at = ImageZoomGeometry::panelPlacement(
        renderer.getOrientation(), ImageZoomGeometry::scaled(fitSize, previewPercent), previewX, previewY, panel);
    ImageZoomGeometry::scaleBits(renderer.getFrameBuffer(), renderer.getDisplayWidthBytes(), panel, panelImage.get(),
                                 (panelImageSize.width + 7) / 8, panelImageSize, at);
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
    return;
  }

  const auto drawFrame = [this](const bool grayscale, bool) {
    ImageBlock::drawPixels(renderer, pixels.get(), size.width, size.height, originX, originY, grayscale);
    if (renderer.getRenderMode() == GfxRenderer::BW) {
      renderer.preserveImagePolarity(originX, originY, size.width, size.height);
    }
    return true;
  };
  if (SETTINGS.imageGrayscale && !dragging) {
    renderImageViewerGrayscale(renderer, drawFrame);
    return;
  }
  renderer.setRenderMode(GfxRenderer::BW);
  renderer.clearScreen();
  if (dragging && panelImage) {
    const auto at = ImageZoomGeometry::panelPlacement(renderer.getOrientation(), size, originX, originY, panel);
    ImageZoomGeometry::blitBits(renderer.getFrameBuffer(), renderer.getDisplayWidthBytes(), panel, panelImage.get(),
                                (panelImageSize.width + 7) / 8, panelImageSize, at.x, at.y);
  } else {
    drawFrame(false, true);
  }
  // The frame before a drag left panel memory matching the screen, so drag frames skip the resync.
  if (!dragging) renderer.cleanupGrayscaleWithFrameBuffer();
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
#endif
