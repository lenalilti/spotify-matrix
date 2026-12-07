#pragma once

#include <vector>

#include "frame.h"
#include "runtime_settings.h"

class MatrixPanel_I2S_DMA;

// HUB75 panel driver. A no-op when MATRIX_PANEL_ENABLED is 0 or init fails,
// so the rest of the firmware runs without a panel attached.
class MatrixOutput {
 public:
  bool begin(const PanelConfig& config);
  // Applies the live-adjustable fields (brightness, colour order, scan mapping).
  void apply(const PanelConfig& config);
  void show(const Frame& frame);
  bool active() const { return panel_ != nullptr; }

 private:
  void rebuildPixelMap(const PanelConfig& config);
  void forgetHistory() { historyValid_[0] = historyValid_[1] = false; }

  MatrixPanel_I2S_DMA* panel_ = nullptr;
  uint8_t scanMode_ = 0;      // fixed at begin(): it sets the DMA geometry
  uint8_t brightness_ = 255;  // percent; 255 forces the first apply
  uint8_t channelMap_[3] = {0, 1, 2};  // panel R/G/B <- source channel index
  // Mapping inputs the pixel map was built for; rebuilt when any changes.
  uint8_t mappedSegment_ = 255;
  bool mappedSwap_ = false;
  int8_t mappedOffsetX_ = 0;
  int8_t mappedOffsetY_ = 0;
  struct Point { int16_t x, y; };
  std::vector<Point> pixelMap_;  // frame (x, y) -> DMA (x, y)
  // What each DMA buffer currently holds, so unchanged pixels are skipped.
  // With double buffering the back buffer holds the frame from two flips ago.
  Frame* history_[2] = {nullptr, nullptr};
  bool historyValid_[2] = {false, false};
  int backBuffer_ = 0;
  uint8_t mappedChannels_[3] = {255, 255, 255};
};
