#include <Arduino.h>
#include <math.h>

#include "idle_scene.h"

namespace {

constexpr Rgb kWaterTop{12, 70, 120};
constexpr Rgb kWaterBottom{0, 18, 48};
constexpr Rgb kSand{150, 118, 66};
constexpr Rgb kWeed{30, 140, 55};
constexpr Rgb kBubble{170, 215, 255};
constexpr Rgb kEye{10, 10, 20};
constexpr int kSandRows = 5;
constexpr int kShimmerRows = 24;  // light ripples fade out below this depth

// Fish sprite facing right: X body, F fin (lighter), E eye, '.' clear.
constexpr int kFishW = 8, kFishH = 5;
constexpr const char* kFishSprite[kFishH] = {
    "...FF...",
    "X.XXXXX.",
    "XXXXXXEX",
    "X.XXXXX.",
    "...FF...",
};

struct Fish {
  Rgb color;
  float y, speed, phase;  // speed in px/s, phase spreads them out
};
constexpr Fish kFish[] = {
    {{255, 120, 0}, 14, 9, 0.0f},
    {{255, 205, 30}, 27, 6, 0.4f},
    {{90, 170, 255}, 38, 11, 0.7f},
    {{255, 105, 150}, 47, 7, 0.2f},
};

struct Weed {
  int x, height;
  float phase;
};
constexpr Weed kWeeds[] = {{6, 22, 0.0f}, {12, 15, 1.3f}, {52, 26, 2.1f}, {58, 17, 0.6f}};

constexpr int kBubbleCount = 7;

Rgb mix(Rgb a, Rgb b, float t) {
  return {(uint8_t)(a.r + (b.r - a.r) * t), (uint8_t)(a.g + (b.g - a.g) * t),
          (uint8_t)(a.b + (b.b - a.b) * t)};
}

Rgb scale(Rgb c, float k) {
  return {(uint8_t)min(255.0f, c.r * k), (uint8_t)min(255.0f, c.g * k), (uint8_t)min(255.0f, c.b * k)};
}

// Stable per-pixel noise for the sand grain.
uint8_t hash(int x, int y) { return (uint8_t)((x * 73856093) ^ (y * 19349663)) >> 4; }

void drawWater(Frame& out, float t) {
  // Shimmer = product of a column wave and a row wave: two sines per line, not per pixel.
  float colWave[kFrameSize];
  for (int x = 0; x < kFrameSize; ++x) colWave[x] = sinf(x * 0.35f + t * 1.3f);
  for (int y = 0; y < kFrameSize - kSandRows; ++y) {
    const Rgb base = mix(kWaterTop, kWaterBottom, y / (float)(kFrameSize - kSandRows));
    const float depth = y < kShimmerRows ? 1.0f - y / (float)kShimmerRows : 0.0f;
    const float rowWave = sinf(y * 0.5f - t * 0.9f);
    for (int x = 0; x < kFrameSize; ++x) {
      out.set(x, y, scale(base, 1.0f + 0.35f * depth * colWave[x] * rowWave));
    }
  }
  for (int y = kFrameSize - kSandRows; y < kFrameSize; ++y) {
    for (int x = 0; x < kFrameSize; ++x) out.set(x, y, scale(kSand, 0.75f + (hash(x, y) & 15) / 40.0f));
  }
}

void drawWeeds(Frame& out, float t) {
  const int bottom = kFrameSize - kSandRows;
  for (const Weed& w : kWeeds) {
    for (int i = 0; i < w.height; ++i) {
      const float up = i / (float)w.height;  // tips sway more than roots
      const int x = w.x + (int)roundf(sinf(t * 1.1f + i * 0.28f + w.phase) * 3.0f * up);
      const Rgb c = scale(kWeed, 0.7f + 0.4f * up);
      out.set(x, bottom - 1 - i, c);
      out.set(x + 1, bottom - 1 - i, scale(c, 0.8f));
    }
  }
}

void drawFish(Frame& out, float t) {
  const float span = kFrameSize + kFishW * 2;  // swim fully off-screen before turning
  for (const Fish& f : kFish) {
    // Ping-pong along the span; the slope of the triangle wave gives the direction.
    const float travel = fmodf(t * f.speed + f.phase * span * 2, span * 2);
    const bool right = travel < span;
    const float x = (right ? travel : span * 2 - travel) - kFishW;
    const int top = (int)roundf(f.y + 2.0f * sinf(t * 0.9f + f.phase * 6));
    const Rgb fin = scale(f.color, 1.25f);
    for (int row = 0; row < kFishH; ++row) {
      for (int col = 0; col < kFishW; ++col) {
        const char cell = kFishSprite[row][right ? col : kFishW - 1 - col];
        const int px = (int)x + col, py = top + row;
        if (cell == 'X') out.set(px, py, f.color);
        else if (cell == 'F') out.set(px, py, fin);
        else if (cell == 'E') out.set(px, py, kEye);
      }
    }
  }
}

void drawBubbles(Frame& out, float t) {
  const float height = kFrameSize - kSandRows;
  for (int i = 0; i < kBubbleCount; ++i) {
    const float speed = 6 + (i * 37 % 7);         // 6-12 px/s
    const float x0 = 8 + (i * 23) % (kFrameSize - 16);
    const float y = height - fmodf(t * speed + i * 17.0f, height + 4);
    const float x = x0 + sinf(t * 2.0f + i) * 1.2f;
    out.blend((int)roundf(x), (int)roundf(y), kBubble, 170);
    if (i % 3 == 0) out.blend((int)roundf(x) + 1, (int)roundf(y), kBubble, 90);  // bigger ones
  }
}

}  // namespace

void renderFishTank(Frame& out, uint32_t nowMs) {
  const float t = nowMs / 1000.0f;
  drawWater(out, t);
  drawWeeds(out, t);
  drawFish(out, t);
  drawBubbles(out, t);
}
