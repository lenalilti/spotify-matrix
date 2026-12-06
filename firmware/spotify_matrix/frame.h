#pragma once

#include <stddef.h>
#include <stdint.h>

#include "config.h"

// Square RGB888 frame drawn at the panel's top-left corner.
constexpr int kFrameSize =
    MATRIX_PANEL_WIDTH < MATRIX_PANEL_HEIGHT ? MATRIX_PANEL_WIDTH : MATRIX_PANEL_HEIGHT;

struct Rgb {
  uint8_t r, g, b;
};

struct Frame {
  static constexpr size_t kBytes = kFrameSize * kFrameSize * 3;
  uint8_t rgb[kBytes];

  void fill(Rgb c) {
    for (size_t i = 0; i < kBytes; i += 3) {
      rgb[i] = c.r;
      rgb[i + 1] = c.g;
      rgb[i + 2] = c.b;
    }
  }

  void set(int x, int y, Rgb c) {
    if (x < 0 || y < 0 || x >= kFrameSize || y >= kFrameSize) return;
    uint8_t* p = &rgb[(y * kFrameSize + x) * 3];
    p[0] = c.r;
    p[1] = c.g;
    p[2] = c.b;
  }

  // Alpha-blend c over the existing pixel; alpha is 0-255.
  void blend(int x, int y, Rgb c, uint8_t alpha) {
    if (x < 0 || y < 0 || x >= kFrameSize || y >= kFrameSize) return;
    uint8_t* p = &rgb[(y * kFrameSize + x) * 3];
    p[0] = (c.r * alpha + p[0] * (255 - alpha)) / 255;
    p[1] = (c.g * alpha + p[1] * (255 - alpha)) / 255;
    p[2] = (c.b * alpha + p[2] * (255 - alpha)) / 255;
  }
};
