#include "record_renderer.h"

#include <math.h>

#include <algorithm>
#include <vector>


namespace {

// Full-size geometry, same ratios as the Python script.
constexpr int kMargin = kFrameSize / 32 > 2 ? kFrameSize / 32 : 2;
constexpr float kFullCenter = (kFrameSize - 1) / 2.0f;
constexpr float kFullRadius = kFrameSize / 2.0f - kMargin;
constexpr float kRimWidth = kFrameSize / 32 > 1 ? kFrameSize / 32 : 1;

constexpr float kLabelRatio = 0.18f;  // centre label radius / disc radius
constexpr float kHoleRatio = 0.07f;   // spindle hole radius / disc radius
constexpr int kTextGap = 1;           // blank pixels between disc and text

constexpr int kSamples = MATRIX_SUPERSAMPLE;
static_assert(kSamples >= 1 && kSamples <= 4, "MATRIX_SUPERSAMPLE must be 1-4");
// Evenly spaced sub-pixel offsets in (-0.5, 0.5), e.g. {-0.25, 0.25} for 2.
constexpr float sampleOffset(int i) { return (i + 0.5f) / kSamples - 0.5f; }
constexpr float kSampleOffsets[4] = {sampleOffset(0), sampleOffset(1), sampleOffset(2),
                                     sampleOffset(3)};

constexpr Rgb kBlack{0, 0, 0};
constexpr Rgb kRim{6, 6, 6};
constexpr Rgb kLabelFill{16, 16, 16};
constexpr uint8_t kLabelFillAlpha = 210;
constexpr Rgb kLabelEdge{220, 220, 220};
constexpr uint8_t kLabelEdgeAlpha = 90;
constexpr Rgb kEmptyLip{55, 55, 55};  // empty record outline
constexpr Rgb kEmptyDot{18, 18, 18};  // empty record centre
constexpr float kEmptyDotRadius = 3.5f;
constexpr Rgb kText{235, 235, 235};
constexpr uint8_t kBandAlpha = 170;  // darkening behind band text
constexpr Rgb kSubText{130, 130, 130};  // artist line, dimmer than the title
constexpr int kPopupMargin = 3;          // min space between box and frame edges
constexpr int kPopupPadX = 4;            // box space left and right of the text
constexpr int kPopupPadY = 2;            // box space above and below the text
constexpr float kPopupRadius = 3;        // box corner radius
constexpr uint8_t kPopupAlpha = 200;     // box darkness
constexpr int kLineGap = 1;              // rows between stacked lines
// Drift: vertical speed relative to horizontal, so the path rarely repeats.
constexpr float kDriftYRatio = 0.73f;

// Sub-samples per pixel edge when measuring circle coverage (4 x 4 = 16).
constexpr int kCoverageGrid = 4;

// Fraction (0-1) of pixel (x, y) whose area lies in the ring (inner, outer]
// around (cx, cy). Partial coverage gives anti-aliased circle edges.
float ringCoverage(int x, int y, float cx, float cy, float inner, float outer) {
  int inside = 0;
  for (int j = 0; j < kCoverageGrid; ++j) {
    for (int i = 0; i < kCoverageGrid; ++i) {
      const float dx = x + (i + 0.5f) / kCoverageGrid - 0.5f - cx;
      const float dy = y + (j + 0.5f) / kCoverageGrid - 0.5f - cy;
      const float d = sqrtf(dx * dx + dy * dy);
      if (d > inner && d <= outer) ++inside;
    }
  }
  return inside / float(kCoverageGrid * kCoverageGrid);
}

// Calls fn(x, y, coverage) for every pixel the ring touches.
template <typename Fn>
void forEachInRing(float cx, float cy, float inner, float outer, Fn fn) {
  const int lo = (int)floorf(cx - outer) - 1, hi = (int)ceilf(cx + outer) + 1;
  const int top = (int)floorf(cy - outer) - 1, bottom = (int)ceilf(cy + outer) + 1;
  for (int y = top; y <= bottom; ++y) {
    for (int x = lo; x <= hi; ++x) {
      const float coverage = ringCoverage(x, y, cx, cy, inner, outer);
      if (coverage > 0.0f) fn(x, y, coverage);
    }
  }
}

uint8_t scaleAlpha(uint8_t alpha, float coverage) { return (uint8_t)(alpha * coverage + 0.5f); }

void drawRing(Frame& f, float cx, float cy, float inner, float outer, Rgb color) {
  forEachInRing(cx, cy, inner, outer,
                [&](int x, int y, float cov) { f.blend(x, y, color, scaleAlpha(255, cov)); });
}

// Where the disc sits for a style; it shrinks to leave room for the text.
struct DiscGeometry {
  float cx, cy, radius;
  float ringInner = 0, ringOuter = 0;  // curved-text band (kAroundDisc only)
};

DiscGeometry discGeometry(const RecordStyle& style, int textHeight) {
  switch (style.text) {
    case TextPlacement::kStripBelow: {
      const float radius = (kFrameSize - textHeight - kTextGap * 2) / 2.0f;
      return {kFullCenter, kTextGap + radius - 0.5f, radius};
    }
    case TextPlacement::kAroundDisc: {
      DiscGeometry g{kFullCenter, kFullCenter, 0};
      g.ringOuter = kFrameSize / 2.0f - 0.5f;
      g.ringInner = g.ringOuter - textHeight;
      g.radius = g.ringInner - kTextGap;
      return g;
    }
    default:
      return {kFullCenter, kFullCenter, kFullRadius};
  }
}

// Static parts of the record (rim, label, hole, black surround) as one
// per-pixel "over" operation: out = premul + art * keep / 255. Rebuilt only
// when the style changes, so each frame only samples the art.
struct RecordOverlay {
  RecordStyle style;
  int textHeight;
  DiscGeometry disc;
  uint8_t premul[kFrameSize * kFrameSize * 3];
  uint8_t keep[kFrameSize * kFrameSize];  // 255 = art fully visible, 0 = hidden
  int8_t spanStart[kFrameSize];           // first/last x with keep > 0, per row
  int8_t spanEnd[kFrameSize];

  // Curved text: per band pixel, the distance along the arc (px, 0 at the
  // top, clockwise) and down the glyph (0 = outer edge).
  struct RingPixel {
    uint16_t index;
    float u, v;
  };
  std::vector<RingPixel> ring;
  float ringLength = 0;  // arc length at the band's mid radius
};

void buildRing(RecordOverlay& overlay) {
  const DiscGeometry& g = overlay.disc;
  const float mid = (g.ringInner + g.ringOuter) / 2.0f;
  overlay.ringLength = 2.0f * (float)M_PI * mid;
  for (int y = 0; y < kFrameSize; ++y) {
    for (int x = 0; x < kFrameSize; ++x) {
      const float dx = x - g.cx, dy = y - g.cy;
      const float d = sqrtf(dx * dx + dy * dy);
      if (d < g.ringInner - 0.5f || d >= g.ringOuter + 0.5f) continue;
      const float u = atan2f(dx, -dy) * mid;  // atan2(dx, -dy) is 0 at the top
      const float v = (g.ringOuter - d) / (g.ringOuter - g.ringInner) * overlay.textHeight;
      overlay.ring.push_back({(uint16_t)(y * kFrameSize + x), u, v});
    }
  }
}

const RecordOverlay& recordOverlay(const RecordStyle& style, int textHeight) {
  static RecordOverlay* overlay = nullptr;
  if (overlay && overlay->style == style && overlay->textHeight == textHeight) return *overlay;
  delete overlay;
  overlay = new RecordOverlay();
  overlay->style = style;
  overlay->textHeight = textHeight;
  overlay->disc = discGeometry(style, textHeight);
  const DiscGeometry& g = overlay->disc;

  // Track premultiplied colour and remaining art weight as floats while composing.
  // Temporary heap buffers (PSRAM): static arrays would pin 64 KB of internal RAM.
  std::vector<float> color(kFrameSize * kFrameSize * 3, 0.0f);
  std::vector<float> weight(kFrameSize * kFrameSize, 0.0f);
  forEachInRing(g.cx, g.cy, -1.0f, g.radius, [&](int x, int y, float cov) {
    if (x >= 0 && y >= 0 && x < kFrameSize && y < kFrameSize) weight[y * kFrameSize + x] = cov;
  });
  auto over = [&](float inner, float outer, Rgb c, uint8_t alpha) {
    forEachInRing(g.cx, g.cy, inner, outer, [&](int x, int y, float cov) {
      if (x < 0 || y < 0 || x >= kFrameSize || y >= kFrameSize) return;
      const int i = y * kFrameSize + x;
      const float a = scaleAlpha(alpha, cov) / 255.0f;
      color[i * 3] = c.r * a + color[i * 3] * (1 - a);
      color[i * 3 + 1] = c.g * a + color[i * 3 + 1] * (1 - a);
      color[i * 3 + 2] = c.b * a + color[i * 3 + 2] * (1 - a);
      weight[i] *= 1 - a;
    });
  };
  const float labelRadius = std::max(4.0f, g.radius * kLabelRatio);
  const float holeRadius = std::max(1.5f, g.radius * kHoleRatio);
  if (style.rim) over(g.radius - kRimWidth, g.radius, kRim, 255);
  over(-1.0f, labelRadius, kLabelFill, kLabelFillAlpha);
  over(labelRadius - 1.0f, labelRadius, kLabelEdge, kLabelEdgeAlpha);
  over(-1.0f, holeRadius, kBlack, 255);

  for (int y = 0; y < kFrameSize; ++y) {
    overlay->spanStart[y] = kFrameSize;
    overlay->spanEnd[y] = -1;
    for (int x = 0; x < kFrameSize; ++x) {
      const int i = y * kFrameSize + x;
      for (int c = 0; c < 3; ++c) overlay->premul[i * 3 + c] = (uint8_t)(color[i * 3 + c] + 0.5f);
      overlay->keep[i] = (uint8_t)(weight[i] * 255.0f + 0.5f);
      if (overlay->keep[i]) {
        overlay->spanStart[y] = std::min<int>(overlay->spanStart[y], x);
        overlay->spanEnd[y] = x;
      }
    }
  }
  if (style.text == TextPlacement::kAroundDisc) buildRing(*overlay);
  return *overlay;
}

// 16.16 fixed point keeps the per-sample cost to a few integer ops.
constexpr int kFixShift = 16;
inline int32_t toFixed(float v) { return (int32_t)(v * (1 << kFixShift)); }

// Bilinear sample at fixed-point (u, v); caller keeps (u, v) inside the image.
inline void sampleFixed(const uint8_t* rgb, int width, int maxX, int maxY, int32_t u, int32_t v,
                        uint32_t sum[3]) {
  int x0 = u >> kFixShift, y0 = v >> kFixShift;
  uint32_t fx = (u >> 8) & 0xFF, fy = (v >> 8) & 0xFF;
  // Last column/row: weight the right/bottom neighbour fully.
  if (x0 > maxX) { x0 = maxX; fx = 256; }
  if (y0 > maxY) { y0 = maxY; fy = 256; }
  const uint8_t* p00 = rgb + (y0 * width + x0) * 3;
  const uint8_t* p01 = p00 + width * 3;
  for (int c = 0; c < 3; ++c) {
    const uint32_t top = p00[c] * (256 - fx) + p00[c + 3] * fx;
    const uint32_t bottom = p01[c] * (256 - fx) + p01[c + 3] * fx;
    sum[c] += (top * (256 - fy) + bottom * fy) >> 16;
  }
}

void drawArt(const ArtImage& art, float angleDeg, const RecordOverlay& overlay, Frame& out) {
  const DiscGeometry& g = overlay.disc;
  // Centre-crop to a square (ImageOps.fit), scaled to the disc diameter, then
  // inverse-rotate. The mapping is affine, so (u, v) steps linearly per pixel.
  const float scale = (float)std::min(art.width, art.height) / (g.radius * 2.0f);
  const float rad = angleDeg * (float)M_PI / 180.0f;
  const float cosS = cosf(rad) * scale, sinS = sinf(rad) * scale;
  const float srcCx = art.width / 2.0f - 0.5f, srcCy = art.height / 2.0f - 0.5f;
  const int32_t duDx = toFixed(cosS), dvDx = toFixed(sinS);

  int32_t offU[kSamples * kSamples], offV[kSamples * kSamples];
  for (int j = 0, k = 0; j < kSamples; ++j) {
    for (int i = 0; i < kSamples; ++i, ++k) {
      offU[k] = toFixed(kSampleOffsets[i] * cosS - kSampleOffsets[j] * sinS);
      offV[k] = toFixed(kSampleOffsets[i] * sinS + kSampleOffsets[j] * cosS);
    }
  }

  const uint8_t* rgb = art.rgb.data();
  const int32_t maxU = toFixed(art.width - 1.0f), maxV = toFixed(art.height - 1.0f);
  constexpr int kCount = kSamples * kSamples;

  memcpy(out.rgb, overlay.premul, Frame::kBytes);
  for (int y = 0; y < kFrameSize; ++y) {
    const int x0 = overlay.spanStart[y], x1 = overlay.spanEnd[y];
    if (x1 < x0) continue;
    const float dx = x0 - g.cx, dy = y - g.cy;
    int32_t u = toFixed(srcCx + dx * cosS - dy * sinS);
    int32_t v = toFixed(srcCy + dx * sinS + dy * cosS);
    for (int x = x0; x <= x1; ++x, u += duDx, v += dvDx) {
      const int i = y * kFrameSize + x;
      const uint32_t keep = overlay.keep[i];
      if (!keep) continue;
      uint32_t sum[3] = {0, 0, 0};
      for (int k = 0; k < kCount; ++k) {
        const int32_t su = constrain(u + offU[k], 0, maxU), sv = constrain(v + offV[k], 0, maxV);
        sampleFixed(rgb, art.width, art.width - 2, art.height - 2, su, sv, sum);
      }
      uint8_t* p = &out.rgb[i * 3];
      for (int c = 0; c < 3; ++c) p[c] = std::min<uint32_t>(255, p[c] + (sum[c] / kCount) * keep / 255);
    }
  }
}

// Wraps a position into [0, period).
float wrap(float value, float period) {
  const float r = fmodf(value, period);
  return r < 0 ? r + period : r;
}

// Position in [0, range] after travelling distance, bouncing off both ends.
int bounce(float distance, int range) {
  if (range <= 0) return 0;
  const float p = fmodf(distance, 2.0f * range);
  return (int)(p < range ? p : 2 * range - p);
}

struct Point {
  int x, y;
};

// Top-left of a block of w x h pixels: centred on the frame, moved by the
// user's offset (+x right, +y up) and kept on screen, or bouncing around
// the frame when drifting.
Point placeBlock(int w, int h, const RecordText& t) {
  const int roomX = kFrameSize - w, roomY = kFrameSize - h;
  if (t.drift) return {bounce(t.driftPx, roomX), bounce(t.driftPx * kDriftYRatio, roomY)};
  return {constrain(roomX / 2 + t.offsetX, std::min(0, roomX), std::max(0, roomX)),
          constrain(roomY / 2 - t.offsetY, std::min(0, roomY), std::max(0, roomY))};
}

// Widest line and total height of the stacked lines.
struct BlockSize {
  int width = 0, height = 0;
};

BlockSize blockSize(const RecordText& t) {
  BlockSize size;
  for (int i = 0; i < t.count; ++i) {
    size.width = std::max(size.width, t.lines[i]->width());
    size.height += t.lines[i]->height() + (i ? kLineGap : 0);
  }
  return size;
}

bool hasText(const RecordText& t) {
  for (int i = 0; i < t.count; ++i) {
    if (!t.lines[i]->empty()) return true;
  }
  return false;
}

// Straight text in columns [left, left + span) from row top: centred if it
// fits, else scrolling left. Whole-pixel steps keep the pixel font crisp.
void drawTextRow(const TextLayer& text, int left, int span, int top, float scrollPx,
                 Rgb color, uint8_t alpha, Frame& out) {
  const bool fits = text.width() <= span;
  const int period = text.period();
  const int scrolled = (int)wrap(scrollPx, period);
  // Left-to-right text starts at the left and moves left; right-to-left text
  // starts at the right and moves right.
  const int origin = fits ? (span - text.width()) / 2
                     : text.rtl() ? span - text.width() + scrolled
                                  : -scrolled;
  for (int v = 0; v < text.height(); ++v) {
    for (int x = 0; x < span; ++x) {
      int u = x - origin;
      if (!fits) u = (u % period + period) % period;  // the next repeat follows after kGap
      const uint8_t a = text.alpha(u, v);
      if (a) out.blend(left + x, top + v, color, a * alpha / 255);
    }
  }
}

// Darkens a rounded rectangle with anti-aliased edges.
void shadeRoundedRect(int left, int top, int width, int height, float r, uint8_t alpha,
                      Frame& out) {
  // Centres of the corner arcs; pixels between them are fully inside.
  const float x0 = left + r - 0.5f, x1 = left + width - r - 0.5f;
  const float y0 = top + r - 0.5f, y1 = top + height - r - 0.5f;
  for (int y = top; y < top + height; ++y) {
    for (int x = left; x < left + width; ++x) {
      const float dx = x < x0 ? x0 - x : x > x1 ? x - x1 : 0.0f;
      const float dy = y < y0 ? y0 - y : y > y1 ? y - y1 : 0.0f;
      const float edge = sqrtf(dx * dx + dy * dy) - r;  // signed distance to the outline
      const float coverage = constrain(0.5f - edge, 0.0f, 1.0f);
      if (coverage > 0) out.blend(x, y, kBlack, scaleAlpha(alpha, coverage));
    }
  }
}

// Bilinear coverage (0-1) of the text at fractional (u, v), for smooth curves.
float textCoverage(const TextLayer& text, float u, float v) {
  u -= 0.5f;
  v -= 0.5f;
  const int u0 = (int)floorf(u), v0 = (int)floorf(v);
  const float fu = u - u0, fv = v - v0;
  return (text.alpha(u0, v0) * (1 - fu) * (1 - fv) + text.alpha(u0 + 1, v0) * fu * (1 - fv) +
          text.alpha(u0, v0 + 1) * (1 - fu) * fv + text.alpha(u0 + 1, v0 + 1) * fu * fv) /
         255.0f;
}

// Lines stacked from row top, each centred in [left, left + span) or
// scrolling there when too long.
void drawLines(const RecordText& t, int left, int span, int top, uint8_t alpha, Frame& out) {
  for (int i = 0; i < t.count; ++i) {
    const Rgb color = t.dimAfterFirst && i > 0 ? kSubText : kText;
    drawTextRow(*t.lines[i], left, span, top, t.scrollPx[i], color, alpha, out);
    top += t.lines[i]->height() + kLineGap;
  }
}

// Text bent around the disc, reading clockwise and turning clockwise with it.
// Text too long for the ring also scrolls by scrollPx.
void drawTextRing(const RecordOverlay& overlay, const TextLayer& text, float scrollPx,
                  float angleDeg, uint8_t alpha, Frame& out) {
  const bool fits = text.width() <= overlay.ringLength;
  const float turnPx = angleDeg / 360.0f * overlay.ringLength;
  const float scroll = text.rtl() ? -scrollPx : scrollPx;
  for (const auto& p : overlay.ring) {
    // Fitting text is centred at the top before turning; wrap so it can pass the bottom.
    const float u = fits ? wrap(p.u + text.width() / 2.0f - turnPx, overlay.ringLength)
                         : wrap(p.u + scroll - turnPx, text.period());
    const float coverage = textCoverage(text, u, p.v);
    if (coverage > 0) {
      out.blend(p.index % kFrameSize, p.index / kFrameSize, kText, scaleAlpha(alpha, coverage));
    }
  }
}

// Lines in a rounded box sized to the text, centred unless moved.
// slidePx pushes it down while it animates in.
void drawPopup(const RecordText& t, uint8_t alpha, float opacity, Frame& out) {
  const BlockSize text = blockSize(t);
  const int maxSpan = kFrameSize - (kPopupMargin + kPopupPadX) * 2;
  const int span = std::min(text.width, maxSpan);
  const int width = span + kPopupPadX * 2;
  const int height = text.height + kPopupPadY * 2;
  const Point at = placeBlock(width, height, t);
  const int top = at.y + (int)(t.slidePx + 0.5f);
  shadeRoundedRect(at.x, top, width, height, kPopupRadius, scaleAlpha(kPopupAlpha, opacity), out);
  drawLines(t, at.x + kPopupPadX, span, top + kPopupPadY, alpha, out);
}

void drawText(const RecordOverlay& overlay, const RecordText& t, Frame& out) {
  const float opacity = t.opacity;
  if (!hasText(t) || opacity <= 0) return;
  const uint8_t alpha = scaleAlpha(255, std::min(opacity, 1.0f));
  const BlockSize text = blockSize(t);
  const int span = std::min(text.width, kFrameSize);
  switch (overlay.style.text) {
    case TextPlacement::kStripBelow: {
      const Point at = placeBlock(span, text.height, t);
      drawLines(t, at.x, span, at.y, alpha, out);
      break;
    }
    case TextPlacement::kBandOverDisc: {
      // The band spans the full width one row past the text above and below.
      const Point at = placeBlock(span, text.height, t);
      for (int y = at.y - 1; y <= at.y + text.height; ++y) {
        for (int x = 0; x < kFrameSize; ++x) out.blend(x, y, kBlack, scaleAlpha(kBandAlpha, opacity));
      }
      drawLines(t, at.x, span, at.y, alpha, out);
      break;
    }
    case TextPlacement::kPopup:
      drawPopup(t, alpha, opacity, out);
      break;
    case TextPlacement::kAroundDisc:
      drawTextRing(overlay, *t.lines[0], t.scrollPx[0], t.ringAngleDeg, alpha, out);
      break;
    case TextPlacement::kOff:
      break;
  }
}

// Text height a layout shapes the disc around; others don't depend on it.
int layoutTextHeight(TextPlacement placement, const RecordText& t) {
  if (t.count == 0) return TextLayer::kDefaultHeight;
  switch (placement) {
    case TextPlacement::kStripBelow: return blockSize(t).height;
    case TextPlacement::kAroundDisc: return t.lines[0]->height();
    default: return TextLayer::kDefaultHeight;
  }
}

// Outline-only record on black. Anti-aliased rings are costly, so the image
// is cached and redrawn only when the disc moves or resizes.
void drawEmptyDisc(const DiscGeometry& g, Frame& out) {
  static Frame* cached = nullptr;
  static float cachedCx = -1, cachedCy = -1, cachedRadius = -1;
  if (!cached || cachedCx != g.cx || cachedCy != g.cy || cachedRadius != g.radius) {
    if (!cached) cached = new Frame();
    cached->fill(kBlack);
    drawRing(*cached, g.cx, g.cy, g.radius - kRimWidth, g.radius, kEmptyLip);
    drawRing(*cached, g.cx, g.cy, -1.0f, kEmptyDotRadius, kEmptyDot);
    cachedCx = g.cx;
    cachedCy = g.cy;
    cachedRadius = g.radius;
  }
  memcpy(out.rgb, cached->rgb, Frame::kBytes);
}

}  // namespace

void renderRecord(const ArtImage* art, float angleDeg, const RecordStyle& style,
                  const RecordText& text, Frame& out) {
  // Only layouts that shrink the disc depend on the text height.
  const RecordOverlay& overlay = recordOverlay(style, layoutTextHeight(style.text, text));
  if (art && art->width >= 2 && art->height >= 2) {
    drawArt(*art, angleDeg, overlay, out);
  } else {
    drawEmptyDisc(overlay.disc, out);
  }
  drawText(overlay, text, out);
}

void renderTextOverlay(const RecordStyle& style, const RecordText& text, Frame& out) {
  RecordStyle overlayStyle = style;
  // Strip and ring only make sense around a disc; the band reads well on anything.
  if (style.text == TextPlacement::kStripBelow || style.text == TextPlacement::kAroundDisc) {
    overlayStyle.text = TextPlacement::kBandOverDisc;
  }
  const RecordOverlay& overlay =
      recordOverlay(overlayStyle, layoutTextHeight(overlayStyle.text, text));
  drawText(overlay, text, out);
}

void renderTestPattern(Frame& out) {
  // Top: red, green, blue, white, yellow, cyan, magenta, black bars, so a
  // swapped or missing channel is obvious. Bottom: grey ramp for bit depth.
  static constexpr Rgb kBars[] = {{255, 0, 0},   {0, 255, 0},   {0, 0, 255},   {255, 255, 255},
                                  {255, 255, 0}, {0, 255, 255}, {255, 0, 255}, {0, 0, 0}};
  constexpr int kBarCount = sizeof(kBars) / sizeof(kBars[0]);
  const int split = kFrameSize * 2 / 3;
  for (int y = 0; y < kFrameSize; ++y) {
    for (int x = 0; x < kFrameSize; ++x) {
      if (y < split) {
        out.set(x, y, kBars[x * kBarCount / kFrameSize]);
      } else {
        const uint8_t level = x * 255 / (kFrameSize - 1);
        out.set(x, y, {level, level, level});
      }
    }
  }
  // White border and diagonal: breaks or offsets reveal row/column mapping errors.
  for (int i = 0; i < kFrameSize; ++i) {
    out.set(i, 0, {255, 255, 255});
    out.set(i, kFrameSize - 1, {255, 255, 255});
    out.set(0, i, {255, 255, 255});
    out.set(kFrameSize - 1, i, {255, 255, 255});
    out.set(i, i, {255, 255, 255});
  }
}
