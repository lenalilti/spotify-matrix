#include "idle_scene.h"

#include <Arduino.h>
#include <math.h>

#include "config.h"

namespace {

// Burnt orange, mustard, avocado, rust, harvest gold, teal, plum, coral.
constexpr Rgb kPalette[] = {{204, 85, 0},  {225, 173, 1}, {110, 140, 20}, {183, 65, 14},
                            {218, 145, 0}, {0, 128, 120}, {130, 40, 110}, {230, 90, 60}};
constexpr int kPaletteSize = sizeof(kPalette) / sizeof(kPalette[0]);
constexpr Rgb kBackground{6, 2, 0};  // warm near-black so the glow has depth

constexpr int kBlobCount = MATRIX_IDLE_BLOBS;
constexpr float kRadius = MATRIX_IDLE_BLOB_RADIUS;
constexpr uint32_t kMoveMs = MATRIX_IDLE_MOVE_S * 1000UL;
constexpr uint32_t kColorMs = MATRIX_IDLE_COLOR_S * 1000UL;
static_assert(kBlobCount >= 1 && kBlobCount <= 6, "MATRIX_IDLE_BLOBS must be 1-6");

// Soft knee: about 2x gain for dim light, approaching 255 for bright.
// A full palette colour (255) maps to 255.
uint8_t toneMap(float v) { return (uint8_t)min(255.0f, 510.0f * v / (v + 255.0f)); }

float randomIn(float lo, float hi) { return lo + (hi - lo) * (random(10000) / 10000.0f); }

float smoothstep(float t) {
  t = constrain(t, 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}

// Each blob eases from one spot to the next, and from one colour to the next,
// on its own staggered clock so they never change in step.
struct Blob {
  float fromX, fromY, toX, toY;
  uint32_t moveStart, moveMs;
  int fromColor, toColor;
  uint32_t colorStart, colorMs;

  void retarget(uint32_t now) {
    fromX = toX;
    fromY = toY;
    toX = randomIn(kRadius * 0.3f, kFrameSize - kRadius * 0.3f);
    toY = randomIn(kRadius * 0.3f, kFrameSize - kRadius * 0.3f);
    moveStart = now;
    moveMs = kMoveMs / 2 + random(kMoveMs);  // 0.5x to 1.5x the base pace
  }

  void recolor(uint32_t now) {
    fromColor = toColor;
    do toColor = random(kPaletteSize); while (toColor == fromColor);
    colorStart = now;
    colorMs = kColorMs / 2 + random(kColorMs);
  }

  void update(uint32_t now) {
    if (now - moveStart >= moveMs) retarget(now);
    if (now - colorStart >= colorMs) recolor(now);
  }

  void position(uint32_t now, float& x, float& y) const {
    const float t = smoothstep((now - moveStart) / (float)moveMs);
    x = fromX + (toX - fromX) * t;
    y = fromY + (toY - fromY) * t;
  }

  // Colours fade only over the first part of each period, then hold.
  void color(uint32_t now, float rgb[3]) const {
    const float t = smoothstep((now - colorStart) / (colorMs * 0.4f));
    const Rgb a = kPalette[fromColor], b = kPalette[toColor];
    rgb[0] = a.r + (b.r - a.r) * t;
    rgb[1] = a.g + (b.g - a.g) * t;
    rgb[2] = a.b + (b.b - a.b) * t;
  }
};

Blob* initBlobs(uint32_t now) {
  static Blob blobs[kBlobCount];
  for (int i = 0; i < kBlobCount; ++i) {
    Blob& b = blobs[i];
    b.toX = randomIn(0, kFrameSize);
    b.toY = randomIn(0, kFrameSize);
    b.toColor = (i * kPaletteSize) / kBlobCount;  // spread the starting colours
    b.retarget(now);
    b.recolor(now);
    b.fromColor = b.toColor;  // start on a colour, no fade-in
  }
  return blobs;
}

}  // namespace

void renderIdle(Frame& out, uint32_t nowMs) {
  static Blob* blobs = initBlobs(nowMs);

  float bx[kBlobCount], by[kBlobCount], color[kBlobCount][3];
  for (int i = 0; i < kBlobCount; ++i) {
    blobs[i].update(nowMs);
    blobs[i].position(nowMs, bx[i], by[i]);
    blobs[i].color(nowMs, color[i]);
  }

  // Each blob adds a soft falloff 1 / (1 + d²/r²)²; summed light is
  // tone-mapped so overlaps glow brighter without clipping to flat white.
  constexpr float kInvR2 = 1.0f / (kRadius * kRadius);
  uint8_t* p = out.rgb;
  for (int y = 0; y < kFrameSize; ++y) {
    for (int x = 0; x < kFrameSize; ++x, p += 3) {
      float sum[3] = {kBackground.r, kBackground.g, kBackground.b};
      for (int i = 0; i < kBlobCount; ++i) {
        const float dx = x - bx[i], dy = y - by[i];
        const float f = 1.0f / (1.0f + (dx * dx + dy * dy) * kInvR2);
        const float w = f * f;
        sum[0] += color[i][0] * w;
        sum[1] += color[i][1] * w;
        sum[2] += color[i][2] * w;
      }
      for (int c = 0; c < 3; ++c) p[c] = toneMap(sum[c]);
    }
  }
}
