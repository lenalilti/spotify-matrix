#include "record_renderer.h"

#include <math.h>

namespace {

// Geometry scales with the frame, using the same ratios as the Python script.
constexpr int kMargin = kFrameSize / 32 > 2 ? kFrameSize / 32 : 2;
constexpr int kDiscSize = kFrameSize - kMargin * 2;
constexpr float kDiscCenter = kMargin + (kDiscSize - 1) / 2.0f;
constexpr float kDiscRadius = kDiscSize / 2.0f;
constexpr int kRimWidth = kFrameSize / 32 > 1 ? kFrameSize / 32 : 1;
constexpr int kHubCenter = kFrameSize / 2;
constexpr int kLabelRadius = kFrameSize / 11 > 5 ? kFrameSize / 11 : 5;
constexpr int kHoleRadius = kFrameSize / 25 > 2 ? kFrameSize / 25 : 2;
constexpr int kIdleDotRadius = kFrameSize / 18 > 3 ? kFrameSize / 18 : 3;

constexpr Rgb kBlack{0, 0, 0};
constexpr Rgb kRim{6, 6, 6};
constexpr Rgb kLabelFill{16, 16, 16};
constexpr uint8_t kLabelFillAlpha = 210;
constexpr Rgb kLabelEdge{220, 220, 220};
constexpr uint8_t kLabelEdgeAlpha = 90;
constexpr Rgb kIdleRing{55, 55, 55};
constexpr Rgb kIdleDot{18, 18, 18};

float distance(int x, int y, float cx, float cy) {
  const float dx = x - cx, dy = y - cy;
  return sqrtf(dx * dx + dy * dy);
}

// Pixels whose centre lies in (inner, outer] from (cx, cy).
template <typename Fn>
void forEachInRing(float cx, float cy, float inner, float outer, Fn fn) {
  const int lo = (int)floorf(cx - outer), hi = (int)ceilf(cx + outer);
  const int top = (int)floorf(cy - outer), bottom = (int)ceilf(cy + outer);
  for (int y = top; y <= bottom; ++y) {
    for (int x = lo; x <= hi; ++x) {
      const float d = distance(x, y, cx, cy);
      if (d > inner && d <= outer) fn(x, y);
    }
  }
}

// PIL-style ellipse of integer radius r around an integer centre pixel.
void fillCircle(Frame& f, int c, int r, Rgb color, uint8_t alpha = 255) {
  forEachInRing(c, c, -1.0f, r + 0.5f, [&](int x, int y) { f.blend(x, y, color, alpha); });
}

void outlineCircle(Frame& f, int c, int r, Rgb color, uint8_t alpha) {
  forEachInRing(c, c, r - 0.5f, r + 0.5f, [&](int x, int y) { f.blend(x, y, color, alpha); });
}

void drawRim(Frame& f, Rgb color) {
  forEachInRing(kDiscCenter, kDiscCenter, kDiscRadius - kRimWidth, kDiscRadius,
                [&](int x, int y) { f.set(x, y, color); });
}

Rgb sampleBilinear(const ArtImage& art, float u, float v) {
  u = constrain(u, 0.0f, art.width - 1.0f);
  v = constrain(v, 0.0f, art.height - 1.0f);
  const int x0 = (int)u, y0 = (int)v;
  const int x1 = min(x0 + 1, art.width - 1), y1 = min(y0 + 1, art.height - 1);
  const float fx = u - x0, fy = v - y0;

  const uint8_t* p00 = &art.rgb[(y0 * art.width + x0) * 3];
  const uint8_t* p10 = &art.rgb[(y0 * art.width + x1) * 3];
  const uint8_t* p01 = &art.rgb[(y1 * art.width + x0) * 3];
  const uint8_t* p11 = &art.rgb[(y1 * art.width + x1) * 3];
  uint8_t out[3];
  for (int i = 0; i < 3; ++i) {
    const float top = p00[i] + (p10[i] - p00[i]) * fx;
    const float bottom = p01[i] + (p11[i] - p01[i]) * fx;
    out[i] = (uint8_t)(top + (bottom - top) * fy + 0.5f);
  }
  return {out[0], out[1], out[2]};
}

}  // namespace

void renderRecord(const ArtImage& art, float angleDeg, Frame& out) {
  out.fill(kBlack);

  // Centre-crop to a square (ImageOps.fit), scaled to the disk diameter.
  const float cropEdge = min(art.width, art.height);
  const float scale = cropEdge / kDiscSize;
  const float srcCx = art.width / 2.0f - 0.5f;
  const float srcCy = art.height / 2.0f - 0.5f;
  const float rad = angleDeg * (float)M_PI / 180.0f;
  const float cosA = cosf(rad), sinA = sinf(rad);

  // Inverse-map each disk pixel into the source: un-rotate, then scale.
  forEachInRing(kDiscCenter, kDiscCenter, -1.0f, kDiscRadius, [&](int x, int y) {
    const float dx = x - kDiscCenter, dy = y - kDiscCenter;
    const float sx = dx * cosA - dy * sinA;
    const float sy = dx * sinA + dy * cosA;
    out.set(x, y, sampleBilinear(art, srcCx + sx * scale, srcCy + sy * scale));
  });

  drawRim(out, kRim);
  fillCircle(out, kHubCenter, kLabelRadius, kLabelFill, kLabelFillAlpha);
  outlineCircle(out, kHubCenter, kLabelRadius, kLabelEdge, kLabelEdgeAlpha);
  fillCircle(out, kHubCenter, kHoleRadius, kBlack);
}

void renderIdle(Frame& out) {
  out.fill(kBlack);
  drawRim(out, kIdleRing);
  fillCircle(out, kHubCenter, kIdleDotRadius, kIdleDot);
}

void renderTestPattern(int offset, Frame& out) {
  static constexpr Rgb kStripes[] = {{255, 0, 0},   {255, 160, 0}, {255, 255, 0},   {0, 255, 0},
                                     {0, 120, 255}, {80, 0, 255},  {255, 255, 255}, {0, 0, 0}};
  constexpr int kCount = sizeof(kStripes) / sizeof(kStripes[0]);
  constexpr int kStripeWidth = kFrameSize / kCount > 1 ? kFrameSize / kCount : 1;

  for (int x = 0; x < kFrameSize; ++x) {
    const int stripe = (((x - offset) % kFrameSize + kFrameSize) % kFrameSize) / kStripeWidth;
    const Rgb color = kStripes[stripe % kCount];
    for (int y = 0; y < kFrameSize; ++y) out.set(x, y, color);
  }
  // White border shows whether the full panel area is addressed.
  for (int i = 0; i < kFrameSize; ++i) {
    out.set(i, 0, {255, 255, 255});
    out.set(i, kFrameSize - 1, {255, 255, 255});
    out.set(0, i, {255, 255, 255});
    out.set(kFrameSize - 1, i, {255, 255, 255});
  }
}
