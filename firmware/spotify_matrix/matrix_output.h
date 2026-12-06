#pragma once

#include "frame.h"

class MatrixPanel_I2S_DMA;

// HUB75 panel driver. A no-op when MATRIX_PANEL_ENABLED is 0 or init fails,
// so the rest of the firmware runs without a panel attached.
class MatrixOutput {
 public:
  bool begin();
  void show(const Frame& frame);
  bool active() const { return panel_ != nullptr; }

 private:
  MatrixPanel_I2S_DMA* panel_ = nullptr;
};
