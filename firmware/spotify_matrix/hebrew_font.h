#pragma once

#include <stdint.h>

class GFXcanvas1;

// Hebrew letters as glyph codes above ASCII: kHebrewFirst + (code point - U+05D0),
// covering alef to tav including the five final forms (U+05D0..U+05EA).
constexpr uint16_t kHebrewFirst = 0x100;
constexpr int kHebrewLetters = 27;

inline bool isHebrewGlyph(uint16_t glyph) {
  return glyph >= kHebrewFirst && glyph < kHebrewFirst + kHebrewLetters;
}

// Draws a Hebrew letter in the classic 5x7 font's cell (5 px wide, 8 rows:
// body on rows 1-6 sharing the Latin baseline, lamed rising to row 0,
// final forms and qof descending to row 7), top-left at (x, y).
void drawHebrewGlyph(GFXcanvas1& canvas, int x, int y, uint16_t glyph);
