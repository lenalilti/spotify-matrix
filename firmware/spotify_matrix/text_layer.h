#pragma once

#include <Arduino.h>

#include <vector>

#include "psram_alloc.h"

// One line of text rendered once into an 8-bit coverage bitmap that
// renderers can sample as it scrolls. Any font can be drawn at any capital
// height: pixel fonts at their native height stay crisp, other sizes are
// area-resampled, which anti-aliases the edges. Lines containing Hebrew are
// laid out right to left where needed and drawn in the Pixel 5x7 font, the
// only one with Hebrew letters.
class TextLayer {
 public:
  static constexpr int kGap = 16;           // blank pixels between scrolling repeats
  static constexpr int kDefaultHeight = 6;  // layout height before any text is set
  static constexpr int kMinCapPx = 3;
  static constexpr int kMaxCapPx = 16;

  static int fontCount();
  static const char* fontName(int font);

  // Rebuilds the bitmap only when an input changes; returns true if it did.
  // capPx is the height of a capital letter in pixels.
  bool setText(const String& utf8, uint8_t font, uint8_t capPx);
  bool empty() const { return width_ == 0; }
  int width() const { return width_; }
  int height() const { return height_; }
  int period() const { return width_ + kGap; }  // scroll distance before it repeats
  uint8_t alpha(int u, int v) const;            // 0-255 coverage, 0 outside the bitmap
  bool rtl() const { return rtl_; }             // reads right to left: start right, scroll right

 private:
  String text_;
  uint8_t font_ = 255;
  uint8_t capPx_ = 0;
  int width_ = 0;
  int height_ = kDefaultHeight;
  bool rtl_ = false;
  PsramVector<uint8_t> alpha_;  // width_ x height_, row-major; PSRAM spares internal RAM
};
