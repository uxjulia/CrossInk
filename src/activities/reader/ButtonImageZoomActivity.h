#pragma once

#include <Epub/blocks/ImageBlock.h>

#include "ImageZoomGeometry.h"
#include "activities/Activity.h"

// Button viewer adapted from Dustan Holland's CrossMoe v1.3.0-rc.1.
// Keep the decoded levels on SD so an X3/X4 only needs a strip of pixels in RAM.
class ButtonImageZoomActivity final : public Activity {
 public:
  ButtonImageZoomActivity(GfxRenderer& renderer, MappedInputManager& input, const ImageBlock& source)
      : Activity("ButtonImageZoom", renderer, input), image(source.zoomSource()) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool isReaderActivity() const override { return true; }

 private:
  void setLevel(int level);
  void drawHints() const;
  bool prepareLevel();
  ImageBlock image;
  ImageZoomGeometry::Size fit, size;
  int x = 0, y = 0;
  static constexpr int FIRST_ZOOM = 2;
  int zoom = 1, maxZoom = 4;
  std::string cachePath;
};
