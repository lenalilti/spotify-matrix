#pragma once

#include <Arduino.h>

#include <vector>

// A line ready to draw: glyphs in left-to-right display order. A glyph is an
// ASCII character (< 0x80) or a Hebrew letter (see hebrew_font.h).
struct DisplayLine {
  std::vector<uint16_t> glyphs;
  bool rtl = false;        // paragraph reads right to left (first letter is Hebrew)
  bool hasHebrew = false;
};

// Decodes UTF-8 to the glyphs the fonts can draw and puts them in visual
// order with a simplified Unicode bidi algorithm: Hebrew runs read right to
// left, Latin words and numbers inside them stay left to right, and brackets
// mirror in right-to-left runs. Latin accents lose their marks (é -> e),
// Hebrew vowel points are dropped, other scripts become '?'. Lines longer
// than maxGlyphs are cut and end in "...".
DisplayLine toDisplayLine(const String& utf8, size_t maxGlyphs);
