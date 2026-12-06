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

// U+00C0..U+00FF without diacritics.
constexpr const char kLatin1Plain[] =
    "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPs"
    "aaaaaaaceeeeiiiidnooooo/ouuuuypy";

// Plain stand-in for common punctuation at U+2010..U+201F (dashes, quotes).
char generalPunctuation(uint16_t cp) {
  if (cp >= 0x2010 && cp <= 0x2015) return '-';
  if (cp >= 0x2018 && cp <= 0x201B) return '\'';
  if (cp >= 0x201C && cp <= 0x201F) return '"';
  if (cp == 0x2026) return '.';
  return '?';
}

}  // namespace

int TextLayer::fontCount() { return kFontCount; }

const char* TextLayer::fontName(int font) {
  return font >= 0 && font < kFontCount ? kFonts[font].name : "";
}

String toDisplayAscii(const String& utf8) {
  String out;
  out.reserve(utf8.length());
  const char* s = utf8.c_str();
  while (*s) {
    const uint8_t c = *s;
    if (c < 0x80) {
      out += (char)c;
      ++s;
      continue;
    }
    // Decode one multi-byte sequence; unknown or broken sequences become '?'.
    int extra = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : 0;
    uint32_t cp = c & (0x3F >> extra);
    ++s;
    for (int i = 0; i < extra && (*s & 0xC0) == 0x80; ++i, ++s) cp = (cp << 6) | (*s & 0x3F);

    if (cp >= 0xC0 && cp <= 0xFF) out += kLatin1Plain[cp - 0xC0];
    else if (cp == 0xA0) out += ' ';
    else if (cp >= 0x2010 && cp <= 0x2026) out += generalPunctuation(cp);
    else out += '?';
  }
  return out;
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

  const GFXfont* gfxFont = kFonts[font].font;
  const LineMetrics line = measureLine(gfxFont);
  const float scale = (float)capPx / line.cap;
  height_ = max(1, (int)ceilf((line.ascent + line.descent) * scale));

  String ascii = toDisplayAscii(utf8);
  ascii.trim();
  if (ascii.length() > kMaxChars) ascii = ascii.substring(0, kMaxChars - 3) + "...";
  if (ascii.isEmpty()) return true;

  // Draw at native size into a 1-bit canvas whose top row is the line's top.
  // Custom GFX fonts draw from the baseline, the classic font from the top.
  const int16_t baseline = gfxFont ? line.ascent : 0;
  GFXcanvas1 probe(1, 1);
  setupCanvas(probe, gfxFont);
  int16_t x1, y1;
  uint16_t w, h;
  probe.getTextBounds(ascii, 0, baseline, &x1, &y1, &w, &h);
  if (!gfxFont && w > 0) --w;  // classic bounds include the spacing column
  if (w == 0) return true;     // only spaces

  const int srcW = x1 + w, srcH = line.ascent + line.descent;
  GFXcanvas1 src(srcW, srcH);
  setupCanvas(src, gfxFont);
  src.setCursor(0, baseline);
  src.print(ascii);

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
  return true;
}

uint8_t TextLayer::alpha(int u, int v) const {
  if (u < 0 || v < 0 || u >= width_ || v >= height_) return 0;
  return alpha_[v * width_ + u];
}
