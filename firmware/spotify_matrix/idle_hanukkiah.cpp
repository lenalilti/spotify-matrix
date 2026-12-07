#include <Arduino.h>
#include <math.h>

#include "idle_scene.h"

namespace {

constexpr Rgb kGold{200, 145, 35};
constexpr Rgb kGoldDark{120, 80, 15};
constexpr Rgb kWax{215, 225, 255};       // white-blue candles
constexpr Rgb kShamashWax{255, 230, 150};
constexpr Rgb kFlameOuter{255, 110, 10};
constexpr Rgb kFlameInner{255, 235, 150};
constexpr Rgb kGlow{255, 120, 20};
constexpr Rgb kBackground{3, 1, 6};

constexpr int kBranches = 4;          // candles on each side of the shamash
constexpr int kSpacing = 7;           // px between candle centres
constexpr int kCenterX = 32;
constexpr int kCupY = 40;             // top of the branch cups
constexpr int kShamashCupY = 33;      // shamash stands higher
constexpr int kCandleH = 9;
constexpr int kBaseY = 58;            // top of the foot

float smoothstep(float e0, float e1, float x) {
  const float t = constrain((x - e0) / (e1 - e0), 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}

// Organic flicker in 0..1 from three unrelated sines.
float flicker(float t, float seed) {
  return 0.5f + 0.25f * sinf(t * 11.0f + seed) + 0.15f * sinf(t * 7.3f + seed * 2.1f) +
         0.1f * sinf(t * 23.0f + seed * 3.7f);
}

void put(Frame& out, int x, int y, Rgb c) { out.set(x, y, c); }

void drawMenorah(Frame& out) {
  // Branches: nested half-circles from the centre stem out to each cup.
  for (int k = 1; k <= kBranches; ++k) {
    const float r = k * kSpacing;
    for (int dx = -k * kSpacing; dx <= k * kSpacing; ++dx) {
      const float dy = sqrtf(max(0.0f, r * r - dx * dx));
      const int y = kCupY + 1 + (int)roundf(dy * 0.55f);  // flattened arc
      put(out, kCenterX + dx, y, kGold);
    }
  }
  // Central stem, foot and the cups' rim.
  for (int y = kShamashCupY + 1; y < kBaseY; ++y) {
    put(out, kCenterX - 1, y, kGold);
    put(out, kCenterX, y, kGoldDark);
  }
  for (int y = kBaseY; y < kBaseY + 3; ++y) {
    const int half = 4 + (y - kBaseY) * 3;
    for (int x = kCenterX - half; x <= kCenterX + half - 1; ++x) put(out, x, y, y == kBaseY ? kGold : kGoldDark);
  }
  for (int k = -kBranches; k <= kBranches; ++k) {
    const int cx = kCenterX + k * kSpacing;
    const int cupY = k == 0 ? kShamashCupY : kCupY;
    for (int x = cx - 2; x <= cx + 1; ++x) put(out, x, cupY, kGold);
  }
}

void drawCandle(Frame& out, int cx, int cupY, Rgb wax) {
  for (int y = cupY - kCandleH; y < cupY; ++y) {
    put(out, cx - 1, y, wax);
    put(out, cx, y, {(uint8_t)(wax.r * 0.75f), (uint8_t)(wax.g * 0.75f), (uint8_t)(wax.b * 0.75f)});
  }
}

// Teardrop flame above the wick, with a warm glow around it.
void drawFlame(Frame& out, float cx, int wickY, float t, float seed) {
  const float f = flicker(t, seed);
  const float height = 4.0f + 2.0f * f;
  const float sway = 0.6f * sinf(t * 5.0f + seed * 1.7f);
  const float baseY = wickY - 0.5f;
  const float glowR = 6.0f + 2.0f * f;

  for (int y = (int)(baseY - height - glowR); y <= wickY + 2; ++y) {
    for (int x = (int)(cx - glowR); x <= (int)(cx + glowR); ++x) {
      // Glow first: soft, dim, fades with distance from the flame centre.
      const float gx = x - cx, gy = y - (baseY - height * 0.4f);
      const float glow = 1.0f - smoothstep(0.0f, glowR, sqrtf(gx * gx + gy * gy));
      if (glow > 0) out.blend(x, y, kGlow, (uint8_t)(glow * glow * (60 + 40 * f)));

      // Flame: width tapers towards the tip; leans with the sway.
      const float up = (baseY - y) / height;  // 0 at the base, 1 at the tip
      if (up < -0.15f || up > 1.0f) continue;
      const float halfW = 1.6f * sqrtf(max(0.0f, 1.0f - up)) * (up < 0 ? 0.6f : 1.0f);
      const float dx = fabsf(x - (cx + sway * up));
      const float edge = smoothstep(halfW + 0.5f, halfW - 0.5f, dx);
      if (edge <= 0) continue;
      const float core = smoothstep(0.75f, 0.1f, up) * smoothstep(halfW, 0.0f, dx);
      const Rgb c{(uint8_t)(kFlameOuter.r + (kFlameInner.r - kFlameOuter.r) * core),
                  (uint8_t)(kFlameOuter.g + (kFlameInner.g - kFlameOuter.g) * core),
                  (uint8_t)(kFlameOuter.b + (kFlameInner.b - kFlameOuter.b) * core)};
      out.blend(x, y, c, (uint8_t)(255 * edge * (0.8f + 0.2f * f)));
    }
  }
}

}  // namespace

void renderHanukkiah(Frame& out, uint32_t nowMs, uint8_t night) {
  const float t = nowMs / 1000.0f;
  night = constrain(night, 1, 8);
  out.fill(kBackground);
  drawMenorah(out);

  // Positions -4..4 left to right; 0 is the shamash. Tonight's candles are the
  // `night` rightmost branches.
  for (int k = -kBranches; k <= kBranches; ++k) {
    const int cx = kCenterX + k * kSpacing;
    const bool shamash = k == 0;
    const int cupY = shamash ? kShamashCupY : kCupY;
    const int fromRight = kBranches - k + (k < 0 ? 0 : 1);  // 1 = rightmost branch
    const bool lit = shamash || fromRight <= night;
    if (!lit) continue;  // no candle on unused branches
    drawCandle(out, cx, cupY, shamash ? kShamashWax : kWax);
    drawFlame(out, cx - 0.5f, cupY - kCandleH - 1, t, k * 1.37f + 0.5f);
  }
}
