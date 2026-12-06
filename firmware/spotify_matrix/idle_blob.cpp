#include <Arduino.h>
#include <math.h>

#include "idle_scene.h"

namespace {

// Warm oranges only, so colour changes stay subtle.
constexpr Rgb kOranges[] = {{255, 110, 0}, {255, 140, 25}, {230, 80, 10}, {255, 165, 60}, {220, 60, 0}};
constexpr int kOrangeCount = sizeof(kOranges) / sizeof(kOranges[0]);
constexpr Rgb kBackground{6, 2, 0};  // warm near-black so the glow has depth

constexpr float kRadius = 20;           // glow size, px
constexpr uint32_t kMoveMs = 7000;      // base glide time (varied 0.5x-1.5x)
constexpr uint32_t kColorMs = 12000;    // base time between colour changes

float randomIn(float lo, float hi) { return lo + (hi - lo) * (random(10000) / 10000.0f); }

float smoothstep(float t) {
  t = constrain(t, 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}

// Soft knee: about 2x gain for dim light, a full colour (255) stays 255.
uint8_t toneMap(float v) { return (uint8_t)min(255.0f, 510.0f * v / (v + 255.0f)); }

// Eases from spot to spot and from colour to colour on independent clocks.
struct Blob {
  float fromX = 0, fromY = 0, toX = 0, toY = 0;
  uint32_t moveStart = 0, moveMs = 1;
  int fromColor = 0, toColor = 0;
  uint32_t colorStart = 0, colorMs = 1;

  void begin(uint32_t now) {
    toX = toY = (kFrameSize - 1) / 2.0f;
    retarget(now);
    recolor(now);
    fromColor = toColor;
  }
  void retarget(uint32_t now) {
    fromX = toX;
    fromY = toY;
    toX = randomIn(kRadius * 0.4f, kFrameSize - kRadius * 0.4f);
    toY = randomIn(kRadius * 0.4f, kFrameSize - kRadius * 0.4f);
    moveStart = now;
    moveMs = kMoveMs / 2 + random(kMoveMs);
  }
  void recolor(uint32_t now) {
    fromColor = toColor;
    do toColor = random(kOrangeCount); while (toColor == fromColor);
    colorStart = now;
    colorMs = kColorMs / 2 + random(kColorMs);
  }
  void update(uint32_t now) {
    if (now - moveStart >= moveMs) retarget(now);
    if (now - colorStart >= colorMs) recolor(now);
  }
};

}  // namespace

void renderOrangeBlob(Frame& out, uint32_t nowMs) {
  static Blob blob;
  static bool started = false;
  if (!started) {
    blob.begin(nowMs);
    started = true;
  }
  blob.update(nowMs);

  const float m = smoothstep((nowMs - blob.moveStart) / (float)blob.moveMs);
  const float bx = blob.fromX + (blob.toX - blob.fromX) * m;
  const float by = blob.fromY + (blob.toY - blob.fromY) * m;
  const float c = smoothstep((nowMs - blob.colorStart) / (blob.colorMs * 0.4f));  // fade, then hold
  const Rgb a = kOranges[blob.fromColor], b = kOranges[blob.toColor];
  const float color[3] = {a.r + (b.r - a.r) * c, a.g + (b.g - a.g) * c, a.b + (b.b - a.b) * c};

  // Soft falloff 1 / (1 + d²/r²)², tone-mapped so the core glows without clipping.
  constexpr float kInvR2 = 1.0f / (kRadius * kRadius);
  const float bg[3] = {kBackground.r, kBackground.g, kBackground.b};
  uint8_t* p = out.rgb;
  for (int y = 0; y < kFrameSize; ++y) {
    for (int x = 0; x < kFrameSize; ++x, p += 3) {
      const float dx = x - bx, dy = y - by;
      const float f = 1.0f / (1.0f + (dx * dx + dy * dy) * kInvR2);
      const float w = f * f;
      for (int k = 0; k < 3; ++k) p[k] = toneMap(bg[k] + color[k] * w);
    }
  }
}
