#include "BmpViewerActivity.h"

#include <Bitmap.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Memory.h>
#include <SdCardFontSystem.h>

#include <algorithm>
#include <iterator>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "Epub/converters/PngToFramebufferConverter.h"
#include "ImageViewerGrayscale.h"
#include "activities/boot_sleep/ImageFolderIndex.h"
#include "activities/home/BookActions.h"
#include "activities/home/FileBrowserActionActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {

bool isViewableImageFile(const std::string& filename) {
  return FsHelpers::hasBmpExtension(filename) || FsHelpers::hasPngExtension(filename);
}

bool isMacOSSidecarFile(const std::string& filename) { return filename.rfind("._", 0) == 0; }

std::string imageDisplayName(const std::string& path) {
  const size_t filenameStart = path.find_last_of('/') + 1;
  const size_t extensionStart = path.find_last_of('.');
  return path.substr(filenameStart, extensionStart - filenameStart);
}

void drawImageError(GfxRenderer& renderer, const MappedInputManager& mappedInput, const char* message) {
  renderer.clearScreen();
  renderer.drawCenteredText(UI_10_FONT_ID, renderer.getScreenHeight() / 2, message);
  const auto labels = mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer(HalDisplay::HALF_REFRESH);
}

}  // namespace

BmpViewerActivity::BmpViewerActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string path)
    : Activity("BmpViewer", renderer, mappedInput), filePath(std::move(path)) {}

void BmpViewerActivity::loadSiblingImages() {
  siblingImages.clear();
  currentImageIndex = -1;

  if (filePath.empty()) return;

  std::string dirPath = FsHelpers::extractFolderPath(filePath);
  size_t lastSlash = filePath.find_last_of('/');
  std::string fileName = (lastSlash != std::string::npos) ? filePath.substr(lastSlash + 1) : filePath;

  auto dir = Storage.open(dirPath.c_str());
  if (!dir || !dir.isDirectory()) {
    if (dir) dir.close();
    return;
  }

  char name[500];
  for (auto file = dir.openNextFile(); file; file = dir.openNextFile()) {
    if (!file.isDirectory()) {
      file.getName(name, sizeof(name));
      if (name[0] != '.' && !isMacOSSidecarFile(name)) {
        std::string fname(name);
        if (isViewableImageFile(fname)) {
          siblingImages.push_back(fname);
        }
      }
    }
    file.close();
  }
  dir.close();

  FsHelpers::sortFileList(siblingImages);

  const auto currentImage = std::find(siblingImages.begin(), siblingImages.end(), fileName);
  if (currentImage != siblingImages.end()) {
    currentImageIndex = static_cast<int>(std::distance(siblingImages.begin(), currentImage));
  }
}

bool BmpViewerActivity::renderPngImage() {
  ImageDimensions dims;
  if (!PngToFramebufferConverter::getDimensionsStatic(filePath, dims)) {
    drawImageError(renderer, mappedInput, "Invalid PNG File");
    return false;
  }

  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  float scale = 1.0f;
  if (dims.width > pageWidth || dims.height > pageHeight) {
    const float scaleX = static_cast<float>(pageWidth) / static_cast<float>(dims.width);
    const float scaleY = static_cast<float>(pageHeight) / static_cast<float>(dims.height);
    scale = std::min(scaleX, scaleY);
  }

  const int drawWidth = std::max(1, static_cast<int>(static_cast<float>(dims.width) * scale));
  const int drawHeight = std::max(1, static_cast<int>(static_cast<float>(dims.height) * scale));
  const int x = (pageWidth - drawWidth) / 2;
  const int y = (pageHeight - drawHeight) / 2;

  RenderConfig config;
  config.x = x;
  config.y = y;
  config.maxWidth = drawWidth;
  config.maxHeight = drawHeight;
  config.useGrayscale = true;
  config.useDithering = true;
  config.performanceMode = false;
  config.useExactDimensions = true;

  bool hasPrevious = (siblingImages.size() > 1 && currentImageIndex > 0);
  bool hasNext = (siblingImages.size() > 1 && currentImageIndex != -1 &&
                  currentImageIndex < static_cast<int>(siblingImages.size()) - 1);

  const auto labels = mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), tr(STR_SET_SLEEP_COVER),
                                            (hasPrevious ? "<" : nullptr), (hasNext ? ">" : nullptr));
  PngToFramebufferConverter converter;
  const bool success = renderImageViewerGrayscale(renderer, [&](bool grayscale, bool completeFrame) {
    config.useGrayscale = grayscale;
    if (!converter.decodeToFramebuffer(filePath, renderer, config)) return false;
    if (renderer.getRenderMode() == GfxRenderer::BW) renderer.preserveImagePolarity(x, y, drawWidth, drawHeight);
    if (completeFrame) GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    return true;
  });
  if (!success) {
    renderer.setRenderMode(GfxRenderer::BW);
    drawImageError(renderer, mappedInput, "Invalid PNG File");
    return false;
  }
  return true;
}

void BmpViewerActivity::onEnter() {
  Activity::onEnter();

  if (siblingImages.empty() && !filePath.empty()) {
    loadSiblingImages();
  }
  requestImageRedraw();
}

void BmpViewerActivity::requestImageRedraw() {
  needsImageRedraw.store(true, std::memory_order_release);
  requestUpdate();
}

void BmpViewerActivity::onFrontlightPanelClosed() {
  // The drop-down panel drew over the top of the image in the shared framebuffer.
  requestImageRedraw();
}

void BmpViewerActivity::render(RenderLock&&) {
  if (!needsImageRedraw.exchange(false, std::memory_order_acq_rel)) return;
  drawImage();
}

void BmpViewerActivity::drawImage() {
  HalFile file;

  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  Rect popupRect = GUI.drawPopup(renderer, tr(STR_LOADING));
  GUI.fillPopupProgress(renderer, popupRect, 20);  // Initial 20% progress

  if (FsHelpers::hasPngExtension(filePath)) {
    renderPngImage();
    return;
  }

  // 1. Open the file
  if (Storage.openFileForRead("BMP", filePath, file)) {
    Bitmap bitmap(file, true, imageToneProfile(renderer.supportsAbsoluteGrayscale()));

    // 2. Parse headers to get dimensions
    if (bitmap.parseHeaders() == BmpReaderError::Ok) {
      int x, y;

      if (bitmap.getWidth() > pageWidth || bitmap.getHeight() > pageHeight) {
        float ratio = static_cast<float>(bitmap.getWidth()) / static_cast<float>(bitmap.getHeight());
        const float screenRatio = static_cast<float>(pageWidth) / static_cast<float>(pageHeight);

        if (ratio > screenRatio) {
          // Wider than screen
          x = 0;
          y = std::round((static_cast<float>(pageHeight) - static_cast<float>(pageWidth) / ratio) / 2);
        } else {
          // Taller than screen
          x = std::round((static_cast<float>(pageWidth) - static_cast<float>(pageHeight) * ratio) / 2);
          y = 0;
        }
      } else {
        // Center small images
        x = (pageWidth - bitmap.getWidth()) / 2;
        y = (pageHeight - bitmap.getHeight()) / 2;
      }

      // 4. Prepare Rendering
      bool hasPrevious = (siblingImages.size() > 1 && currentImageIndex > 0);
      bool hasNext = (siblingImages.size() > 1 && currentImageIndex != -1 &&
                      currentImageIndex < static_cast<int>(siblingImages.size()) - 1);

      const auto labels = mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), tr(STR_SET_SLEEP_COVER),
                                                (hasPrevious ? "<" : nullptr), (hasNext ? ">" : nullptr));

      GUI.fillPopupProgress(renderer, popupRect, 50);

      const auto drawFrame = [&]() {
        if (!renderer.drawBitmap(bitmap, x, y, pageWidth, pageHeight)) return false;
        GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
        return true;
      };
      renderer.clearScreen();
      bool success = drawFrame();
      if (success && bitmap.hasGreyscale() && renderer.supportsAbsoluteGrayscale()) {
        // Direct is an advertised complete-plane upgrade; rejected starts retain
        // the established Absolute sequence without guessing a board identity.
        success = (renderer.supportsDirectGrayscale() && renderer.displayDirectGrayscaleBase()) ||
                  renderer.displayAbsoluteGrayscaleBase();
        for (const auto mode : {GfxRenderer::GRAYSCALE_LSB, GfxRenderer::GRAYSCALE_MSB}) {
          if (!success) break;
          success = bitmap.rewindToData() == BmpReaderError::Ok;
          if (!success) break;
          renderer.clearScreen();
          renderer.setRenderMode(mode);
          success = drawFrame();
          if (!success) break;
          if (mode == GfxRenderer::GRAYSCALE_LSB)
            renderer.copyGrayscaleLsbBuffers();
          else
            renderer.copyGrayscaleMsbBuffers();
        }
        if (success) renderer.displayGrayBuffer();
        renderer.setRenderMode(GfxRenderer::BW);
        // Popups need the original B/W image, not the last gray selector plane.
        if (success) {
          renderer.clearScreen();
          success = bitmap.rewindToData() == BmpReaderError::Ok && drawFrame();
          if (success) renderer.cleanupGrayscaleWithFrameBuffer();
        }
      } else if (success) {
        renderer.displayBuffer(HalDisplay::FAST_REFRESH);
      }
      if (!success) {
        LOG_ERR("BMP", "Failed to render complete BMP image");
        drawImageError(renderer, mappedInput, tr(STR_FAILED_LOWER));
      }

    } else {
      // Handle file parsing error
      drawImageError(renderer, mappedInput, "Invalid BMP File");
    }

    file.close();
  } else {
    // Handle file open error
    drawImageError(renderer, mappedInput, "Could not open file");
  }
}

void BmpViewerActivity::onExit() {
  Activity::onExit();
  renderer.clearScreen();
  renderer.displayBuffer(HalDisplay::HALF_REFRESH);
}

void BmpViewerActivity::confirmSetSleepCover() {
  std::string subject = imageDisplayName(filePath);
  if (FsHelpers::hasPngExtension(filePath) && SETTINGS.sleepScreen != CrossPointSettings::OVERLAY &&
      SETTINGS.sleepScreen != CrossPointSettings::COVER_OVERLAY) {
    subject += "\n";
    subject += tr(STR_PIN_PNG_WARNING);
  }
  auto confirmation =
      makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, tr(STR_SET_SLEEP_COVER_CONFIRM), subject);
  if (!confirmation) {
    LOG_ERR("BmpViewer", "OOM: sleep image confirmation");
    return;
  }
  needsImageRedraw.store(true, std::memory_order_release);
  startActivityForResult(std::move(confirmation), [this](const ActivityResult& result) {
    if (!result.isCancelled)
      doSetSleepCover();
    else
      requestImageRedraw();
  });
}

void BmpViewerActivity::doSetSleepCover() {
  // The popups draw from this task; wait for any image redraw on the render task.
  RenderLock lock(*this);
  GUI.drawPopup(renderer, tr(STR_LOADING));

  APP_STATE.favoriteSleepImagePath = filePath;
  if (APP_STATE.saveToFile()) {
    LOG_INF("BmpViewer", "Pinned favorite sleep image: %s", filePath.c_str());

    // PNG covers render in the overlay sleep modes; other modes silently skip them (see
    // selectPinnedSleepImage() in SleepActivity.cpp), so switch the setting for the user.
    if (FsHelpers::hasPngExtension(filePath) &&
        SETTINGS.sleepScreen != CrossPointSettings::SLEEP_SCREEN_MODE::OVERLAY &&
        SETTINGS.sleepScreen != CrossPointSettings::COVER_OVERLAY) {
      SETTINGS.sleepScreen = CrossPointSettings::SLEEP_SCREEN_MODE::OVERLAY;
      if (SETTINGS.saveToFile()) {
        LOG_INF("BmpViewer", "Switched sleep wallpaper mode to Page Overlay for PNG cover");
      } else {
        LOG_ERR("BmpViewer", "Failed to save sleep wallpaper mode after setting PNG cover");
      }
    }

    GUI.drawPopup(renderer, tr(STR_DONE));
  } else {
    LOG_ERR("BmpViewer", "Failed to save favorite sleep image path: %s", filePath.c_str());
    GUI.drawPopup(renderer, tr(STR_FAILED_LOWER));
  }
  lock.unlock();

  delay(1000);
  requestImageRedraw();
}

void BmpViewerActivity::unpinSleepFavorite() {
  APP_STATE.favoriteSleepImagePath.clear();
  if (!APP_STATE.saveToFile()) {
    LOG_ERR("BmpViewer", "Failed to clear favorite sleep image");
    return;
  }
  LOG_INF("BmpViewer", "Cleared favorite sleep image");
}

void BmpViewerActivity::pinBootFavorite() {
  APP_STATE.favoriteBootImagePath = filePath;
  if (!APP_STATE.saveToFile()) {
    LOG_ERR("BmpViewer", "Failed to save favorite boot image path: %s", filePath.c_str());
    return;
  }
  LOG_INF("BmpViewer", "Pinned favorite boot image: %s", filePath.c_str());
}

void BmpViewerActivity::unpinBootFavorite() {
  APP_STATE.favoriteBootImagePath.clear();
  if (!APP_STATE.saveToFile()) {
    LOG_ERR("BmpViewer", "Failed to clear favorite boot image");
    return;
  }
  LOG_INF("BmpViewer", "Cleared favorite boot image");
}

void BmpViewerActivity::promptDeleteImage() {
  const std::string path = filePath;
  needsImageRedraw.store(true, std::memory_order_release);  // the prompt draws over the image
  startActivityForResult(
      std::make_unique<ConfirmationActivity>(renderer, mappedInput, BookActions::confirmationHeading(StrId::STR_DELETE),
                                             imageDisplayName(path)),
      [this, path](const ActivityResult& result) {
        if (result.isCancelled) return;
        if (!Storage.remove(path.c_str())) {
          LOG_ERR("BmpViewer", "Failed to delete image: %s", path.c_str());
          return;
        }
        ImageFolderIndex::invalidateForPath(path.c_str());
        sdFontSystem.markRegistryDirtyForPath(path.c_str());
        if (APP_STATE.favoriteSleepImagePath == path) {
          unpinSleepFavorite();
        }
        if (APP_STATE.favoriteBootImagePath == path) {
          unpinBootFavorite();
        }
        activityManager.goToFileBrowser(path);
      });
}

void BmpViewerActivity::showContextMenu() {
  std::vector<FileBrowserActionActivity::MenuItem> items = BookActions::buildBookActionItems(filePath, false);
  if (BookActions::canSendNearby(filePath)) {
    items.push_back({FileBrowserAction::SendNearby, StrId::STR_SEND_NEARBY_BOOK});
  }

  const bool isPinned = APP_STATE.favoriteSleepImagePath == filePath;
  items.push_back({isPinned ? FileBrowserAction::UnpinFavorite : FileBrowserAction::PinFavorite,
                   isPinned ? StrId::STR_UNPIN_AS_FAVORITE : StrId::STR_PIN_AS_FAVORITE});

  if (FsHelpers::hasBmpExtension(filePath)) {
    const bool isBootPinned = APP_STATE.favoriteBootImagePath == filePath;
    items.push_back({isBootPinned ? FileBrowserAction::UnpinBootFavorite : FileBrowserAction::PinBootFavorite,
                     isBootPinned ? StrId::STR_CLEAR_BOOT_SCREEN : StrId::STR_SET_AS_BOOT_SCREEN});
  }

  needsImageRedraw.store(true, std::memory_order_release);  // the menu draws over the image
  startActivityForResult(std::make_unique<FileBrowserActionActivity>(renderer, mappedInput, imageDisplayName(filePath),
                                                                     std::move(items), false, false),
                         [this](const ActivityResult& result) {
                           if (result.isCancelled) return;

                           const auto* actionResult = std::get_if<FileBrowserActionResult>(&result.data);
                           if (actionResult == nullptr) return;

                           switch (static_cast<FileBrowserAction>(actionResult->action)) {
                             case FileBrowserAction::Delete:
                               promptDeleteImage();
                               return;
                             case FileBrowserAction::SendNearby:
                               activityManager.goToNearbyBookSend(filePath, false);
                               return;
                             case FileBrowserAction::PinFavorite:
                               confirmSetSleepCover();
                               return;
                             case FileBrowserAction::UnpinFavorite:
                               unpinSleepFavorite();
                               return;
                             case FileBrowserAction::PinBootFavorite:
                               pinBootFavorite();
                               return;
                             case FileBrowserAction::UnpinBootFavorite:
                               unpinBootFavorite();
                               return;
                             case FileBrowserAction::DeleteCache:
                             case FileBrowserAction::ReadingStats:
                             case FileBrowserAction::ToggleBookStatsTracking:
                             case FileBrowserAction::SyncProgress:
                             case FileBrowserAction::UploadFolderProgress:
                             case FileBrowserAction::SetSleepFolder:
                             case FileBrowserAction::ClearSleepFolder:
                             case FileBrowserAction::ToggleCompleted:
                             case FileBrowserAction::RemoveFromRecents:
                             case FileBrowserAction::DeleteStats:
                             case FileBrowserAction::ViewBookmarks:
                             case FileBrowserAction::ViewClippings:
                             case FileBrowserAction::DeleteBookmarks:
                             case FileBrowserAction::DeleteClippings:
                             case FileBrowserAction::EpubRenderMode:
                             case FileBrowserAction::ResetReaderSettings:
                             case FileBrowserAction::Rename:
                               return;
                           }
                         });
}

void BmpViewerActivity::loop() {
  // Keep CPU awake/polling so 1st click works
  Activity::loop();

  auto openSibling = [this](const int delta) {
    if (currentImageIndex < 0) {
      return false;
    }
    const int nextIndex = currentImageIndex + delta;
    if (siblingImages.size() <= 1 || nextIndex < 0 || nextIndex >= static_cast<int>(siblingImages.size())) {
      return false;
    }
    std::string dirPath = FsHelpers::extractFolderPath(filePath);
    if (dirPath.back() != '/') dirPath += "/";
    {
      // render() reads filePath and currentImageIndex on the render task.
      RenderLock lock(*this);
      currentImageIndex = nextIndex;
      filePath = dirPath + siblingImages[currentImageIndex];
    }
    requestImageRedraw();
    return true;
  };

  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    activityManager.goToFileBrowser(filePath);
    return;
  }

  if (mappedInput.hasTouchHardware()) {
    constexpr unsigned long CONTEXT_MENU_HOLD_MS = 1000;
    int touchX = 0;
    int touchY = 0;
    if (mappedInput.isScreenTouchLongPress(touchX, touchY, CONTEXT_MENU_HOLD_MS)) {
      mappedInput.suppressCurrentTouchContact();
      showContextMenu();
      return;
    }
    if (mappedInput.wasScreenTapped(touchX, touchY)) {
      showContextMenu();
      return;
    }
  }

  const auto swipe = mappedInput.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Left) {
    openSibling(1);
    return;
  }
  if (swipe == MappedInputManager::SwipeDir::Right) {
    openSibling(-1);
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (isViewableImageFile(filePath)) {
      confirmSetSleepCover();
    }
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Left) ||
      mappedInput.wasReleased(MappedInputManager::Button::Up)) {
    openSibling(-1);
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Right) ||
      mappedInput.wasReleased(MappedInputManager::Button::Down)) {
    openSibling(1);
    return;
  }
}
