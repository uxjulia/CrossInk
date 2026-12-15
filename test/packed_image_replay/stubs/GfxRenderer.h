#pragma once

#include <cstdint>

struct GfxRenderer {
  enum RenderMode { BW, GRAYSCALE_LSB, GRAYSCALE_MSB };
  enum Orientation { Portrait, PortraitInverted, LandscapeClockwise, LandscapeCounterClockwise };

  uint8_t* buffer;
  int origin;
  int rows;
  bool absolute;
  bool inverted;
  RenderMode mode;
  Orientation orientation;
  uint8_t* getWriteTarget() const { return buffer; }
  int getWriteOriginY() const { return origin; }
  int getWriteRows() const { return rows; }
  RenderMode getRenderMode() const { return mode; }
  bool grayPlanesAreAbsolute() const { return absolute; }
  bool isDisplayInverted() const { return inverted; }
  int getDisplayWidth() const { return 32; }
  int getDisplayHeight() const { return 32; }
  int getDisplayWidthBytes() const { return 4; }
  Orientation getOrientation() const { return orientation; }
};
