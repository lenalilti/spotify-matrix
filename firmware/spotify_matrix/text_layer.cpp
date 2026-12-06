#include "text_layer.h"

#include <Adafruit_GFX.h>
#include <Fonts/FreeMono12pt7b.h>
#include <Fonts/FreeSans12pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSerif12pt7b.h>
#include <Fonts/Org_01.h>
#include <Fonts/Picopixel.h>
#include <Fonts/Tiny3x3a2pt7b.h>
#include <Fonts/TomThumb.h>
#include <math.h>

#include "bidi_text.h"
#include "hebrew_font.h"

namespace {

// Selectable fonts, in the order the preview page lists them. nullptr is the
// classic built-in 5x7 font. Smooth fonts use 12 pt sources so downscaling
// has detail to average.
struct FontOption {
  const char* name;
  const GFXfont* font;
};

constexpr FontOption kFonts[] = {
    {"Pixel 3x5", &TomThumb},
    {"Pixel 5x7", nullptr},
    {"Picopixel", &Picopixel},
    {"Org", &Org_01},
    {"Tiny 3x3", &Tiny3x3a2pt7b},
    {"Sans", &FreeSans12pt7b},
    {"Sans Bold", &FreeSansBold12pt7b},
    {"Serif", &FreeSerif12pt7b},
    {"Mono", &FreeMono12pt7b},
};
constexpr int kFontCount = sizeof(kFonts) / sizeof(kFonts[0]);

constexpr int kMaxChars = 120;  // keeps the bitmap small for very long titles
constexpr int kClassicAdvance = 6;  // classic font cell: 5 px glyph + 1 px gap
constexpr int kClassicFontIndex = 1;  // "Pixel 5x7" in kFonts, which Hebrew matches
// Sets the line box: tallest ascenders and deepest descenders in ASCII.
constexpr const char* kLineProbe = "Hbdfhklgjpqy|()";

// Vertical metrics of a font at its native size, in source pixels.
struct LineMetrics {
  int ascent;   // rows above the baseline
  int descent;  // rows below the baseline
  int cap;      // capital height
};

void setupCanvas(GFXcanvas1& c, const GFXfont* font) {
  c.setFont(font);
  c.setTextWrap(false);
  c.setTextColor(1);
}

LineMetrics measureLine(const GFXfont* font) {
  if (!font) return {7, 1, 7};  // classic font: 7 rows of capitals, 1 descender row
  GFXcanvas1 probe(1, 1);
  setupCanvas(probe, font);
  int16_t x1, y1;
  uint16_t w, h;
  probe.getTextBounds(kLineProbe, 0, 0, &x1, &y1, &w, &h);
  LineMetrics m{-y1, y1 + (int)h, 0};
  probe.getTextBounds("H", 0, 0, &x1, &y1, &w, &h);
  m.cap = max<int>(1, h);
  return m;
}

// Area-weighted overlap of destination cell i (scale s) with source cell j.
float overlap(int i, int j, float s) {
  const float a = i / s, b = (i + 1) / s;
  return max(0.0f, min(b, j + 1.0f) - max(a, (float)j));
}

}  // namespace

int TextLayer::fontCount() { return kFontCount; }

const char* TextLayer::fontName(int font) {
  return font >= 0 && font < kFontCount ? kFonts[font].name : "";
}

bool TextLayer::setText(const String& utf8, uint8_t font, uint8_t capPx) {
  if (font >= kFontCount) font = 0;
  capPx = constrain(capPx, kMinCapPx, kMaxCapPx);
  if (utf8 == text_ && font == font_ && capPx == capPx_) return false;
  text_ = utf8;
  font_ = font;
  capPx_ = capPx;
  alpha_.clear();
  width_ = 0;

  const DisplayLine display = toDisplayLine(utf8, kMaxChars);
  rtl_ = display.rtl;
  // Only the classic cell has Hebrew glyphs, so such lines use it throughout.
  const GFXfont* gfxFont = kFonts[display.hasHebrew ? kClassicFontIndex : font].font;
  const LineMetrics line = measureLine(gfxFont);
  const float scale = (float)capPx / line.cap;
  height_ = max(1, (int)ceilf((line.ascent + line.descent) * scale));
  if (display.glyphs.empty()) return true;

  // Draw at native size into a 1-bit canvas whose top row is the line's top.
  const int srcH = line.ascent + line.descent;
  GFXcanvas1* drawn = nullptr;
  int srcW = 0;
  if (gfxFont) {
    // Custom GFX fonts (no Hebrew): plain ASCII, drawn from the baseline.
    String ascii;
    for (uint16_t g : display.glyphs) ascii += (char)g;
    GFXcanvas1 probe(1, 1);
    setupCanvas(probe, gfxFont);
    int16_t x1, y1;
    uint16_t w, h;
    probe.getTextBounds(ascii, 0, line.ascent, &x1, &y1, &w, &h);
    if (w == 0) return true;  // only spaces
    srcW = x1 + w;
    drawn = new GFXcanvas1(srcW, srcH);
    setupCanvas(*drawn, gfxFont);
    drawn->setCursor(0, line.ascent);
    drawn->print(ascii);
  } else {
    // Classic cells, one glyph at a time so Hebrew letters can sit among ASCII.
    srcW = display.glyphs.size() * kClassicAdvance - 1;  // no trailing gap
    drawn = new GFXcanvas1(srcW, srcH);
    setupCanvas(*drawn, nullptr);
    int x = 0;
    for (uint16_t g : display.glyphs) {
      if (isHebrewGlyph(g)) drawHebrewGlyph(*drawn, x, 0, g);
      else drawn->drawChar(x, 0, (char)g, 1, 1, 1);  // bg == colour: no background
      x += kClassicAdvance;
    }
  }
  const GFXcanvas1& src = *drawn;

  // Area-resample to the target size: each output pixel is the fraction of
  // its footprint covered by ink. A scale of 1 copies pixels unchanged.
  width_ = max(1, (int)ceilf(srcW * scale));
  alpha_.assign(width_ * height_, 0);
  const float norm = scale * scale * 255.0f;
  for (int y = 0; y < height_; ++y) {
    const int sy0 = (int)floorf(y / scale), sy1 = min(srcH - 1, (int)ceilf((y + 1) / scale) - 1);
    for (int x = 0; x < width_; ++x) {
      const int sx0 = (int)floorf(x / scale), sx1 = min(srcW - 1, (int)ceilf((x + 1) / scale) - 1);
      float sum = 0;
      for (int sy = sy0; sy <= sy1; ++sy) {
        const float wy = overlap(y, sy, scale);
        for (int sx = sx0; sx <= sx1; ++sx) {
          if (src.getPixel(sx, sy)) sum += wy * overlap(x, sx, scale);
        }
      }
      alpha_[y * width_ + x] = (uint8_t)min(255.0f, sum * norm + 0.5f);
    }
  }
  delete drawn;
  return true;
}

uint8_t TextLayer::alpha(int u, int v) const {
  if (u < 0 || v < 0 || u >= width_ || v >= height_) return 0;
  return alpha_[v * width_ + u];
}
