#include "idle_scene.h"

#include <Arduino.h>
#include <math.h>

#include "config.h"

namespace {

// Burnt orange, mustard, avocado, harvest gold, rust, teal, plum, coral.
// Neighbours blend well, so gradients through the list stay warm and groovy.
constexpr Rgb kPalette[] = {{204, 85, 0},  {225, 173, 1}, {110, 140, 20}, {218, 145, 0},
                            {183, 65, 14}, {0, 128, 120}, {130, 40, 110}, {230, 90, 60}};
constexpr int kPaletteSize = sizeof(kPalette) / sizeof(kPalette[0]);
constexpr Rgb kBackground{6, 2, 0};  // warm near-black

constexpr uint32_t kSceneMs = MATRIX_IDLE_SCENE_S * 1000UL;
constexpr uint32_t kFadeMs = MATRIX_IDLE_FADE_MS;
static_assert(kFadeMs < kSceneMs, "MATRIX_IDLE_FADE_MS must be shorter than a scene");

constexpr float kCenter = (kFrameSize - 1) / 2.0f;
constexpr float kTwoPi = 6.2831853f;

// Per-pixel trig dominates the cost, so use a sine table with linear
// interpolation and a polynomial atan2 (both accurate to well under a
// colour step at this resolution).
constexpr int kSinTableSize = 1024;

float fastSin(float x) {
  static float* table = [] {
    float* t = new float[kSinTableSize + 1];
    for (int i = 0; i <= kSinTableSize; ++i) t[i] = sinf(i * kTwoPi / kSinTableSize);
    return t;
  }();
  float turns = x / kTwoPi;
  turns -= floorf(turns);
  const float pos = turns * kSinTableSize;
  const int i = (int)pos;
  return table[i] + (table[i + 1] - table[i]) * (pos - i);
}

float fastCos(float x) { return fastSin(x + kTwoPi / 4); }

// atan2 approximation, max error about 0.005 rad.
float fastAtan2(float y, float x) {
  const float ax = fabsf(x), ay = fabsf(y);
  const float mx = max(ax, ay), mn = min(ax, ay);
  if (mx == 0) return 0;
  const float a = mn / mx, s = a * a;
  float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
  if (ay > ax) r = 1.57079637f - r;
  if (x < 0) r = 3.14159274f - r;
  return y < 0 ? -r : r;
}

float smoothstep(float edge0, float edge1, float x) {
  const float t = constrain((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}

// Cyclic, smooth lookup through the palette: one unit of t spans it all.
void palette(float t, float rgb[3]) {
  t -= floorf(t);
  const float p = t * kPaletteSize;
  const int i = (int)p;
  const float f = smoothstep(0.0f, 1.0f, p - i);
  const Rgb a = kPalette[i], b = kPalette[(i + 1) % kPaletteSize];
  rgb[0] = a.r + (b.r - a.r) * f;
  rgb[1] = a.g + (b.g - a.g) * f;
  rgb[2] = a.b + (b.b - a.b) * f;
}

void put(uint8_t* p, const float rgb[3], float brightness) {
  for (int c = 0; c < 3; ++c) p[c] = (uint8_t)constrain(rgb[c] * brightness, 0.0f, 255.0f);
}

// One big lava-lamp blob: four metaballs orbiting a drifting centre merge
// into a single wobbling shape with a soft glow around it.
void lavaBlob(float t, Frame& out) {
  constexpr int kBalls = 4;
  constexpr float kBallR2 = 10.0f * 10.0f;
  const float cx = kCenter + 12 * fastSin(t * 0.11f), cy = kCenter + 10 * fastSin(t * 0.083f + 1);
  float bx[kBalls], by[kBalls];
  for (int k = 0; k < kBalls; ++k) {
    bx[k] = cx + 9 * fastSin(t * (0.5f + 0.13f * k) + k * 1.6f);
    by[k] = cy + 9 * fastCos(t * (0.37f + 0.11f * k) + k * 2.1f);
  }
  float body[3], glow[3];
  palette(t * 0.015f, body);
  palette(t * 0.015f + 0.35f, glow);

  uint8_t* p = out.rgb;
  for (int y = 0; y < kFrameSize; ++y) {
    for (int x = 0; x < kFrameSize; ++x, p += 3) {
      float field = 0;
      for (int k = 0; k < kBalls; ++k) {
        const float dx = x - bx[k], dy = y - by[k];
        field += kBallR2 / (dx * dx + dy * dy + 1);
      }
      const float inside = smoothstep(0.9f, 1.4f, field);
      const float halo = min(1.0f, field * 0.45f) * (1 - inside);
      const float shine = 0.75f + 0.25f * smoothstep(1.4f, 4.0f, field);  // brighter core
      const float bg[3] = {kBackground.r, kBackground.g, kBackground.b};
      float rgb[3];
      for (int c = 0; c < 3; ++c) rgb[c] = bg[c] + body[c] * inside * shine + glow[c] * halo * 0.35f;
      put(p, rgb, 1.0f);
    }
  }
}

// Classic demoscene plasma: overlapping sine waves mapped through the palette.
void plasma(float t, Frame& out) {
  const float px = kCenter + 20 * fastSin(t * 0.21f), py = kCenter + 20 * fastCos(t * 0.17f);
  uint8_t* p = out.rgb;
  for (int y = 0; y < kFrameSize; ++y) {
    for (int x = 0; x < kFrameSize; ++x, p += 3) {
      const float dx = x - px, dy = y - py;
      const float v = fastSin(x * 0.11f + t * 0.6f) + fastSin(y * 0.09f - t * 0.45f) +
                      fastSin((x + y) * 0.06f + t * 0.3f) + fastSin(sqrtf(dx * dx + dy * dy) * 0.14f - t);
      float rgb[3];
      palette(v * 0.12f + t * 0.02f, rgb);
      put(p, rgb, 0.85f);
    }
  }
}

// Three-armed spiral slowly turning, hypnotic.
void spiral(float t, Frame& out) {
  constexpr float kArms = 3;
  uint8_t* p = out.rgb;
  for (int y = 0; y < kFrameSize; ++y) {
    for (int x = 0; x < kFrameSize; ++x, p += 3) {
      const float dx = x - kCenter, dy = y - kCenter;
      const float d = sqrtf(dx * dx + dy * dy);
      const float a = fastAtan2(dy, dx) / kTwoPi;  // -0.5 .. 0.5 turns
      const float v = a * kArms + d * 0.06f - t * 0.25f;
      const float arm = 0.55f + 0.45f * fastCos(v * kTwoPi);  // light and dark arms
      float rgb[3];
      palette(v / kArms + t * 0.01f, rgb);
      put(p, rgb, arm * smoothstep(0.0f, 4.0f, d));  // dark eye in the middle
    }
  }
}

// Rings rippling out from a drifting centre, bent by a slow wobble.
void rings(float t, Frame& out) {
  const float cx = kCenter + 14 * fastSin(t * 0.13f), cy = kCenter + 14 * fastSin(t * 0.1f + 2);
  uint8_t* p = out.rgb;
  for (int y = 0; y < kFrameSize; ++y) {
    for (int x = 0; x < kFrameSize; ++x, p += 3) {
      const float dx = x - cx, dy = y - cy;
      const float d = sqrtf(dx * dx + dy * dy) + 2.5f * fastSin(x * 0.15f + t) * fastSin(y * 0.12f - t);
      const float band = 0.5f + 0.5f * fastSin(d * 0.45f - t * 1.6f);
      float rgb[3];
      palette(d / 48.0f - t * 0.05f, rgb);
      put(p, rgb, 0.25f + 0.75f * band);
    }
  }
}

// Wavy 70s stripe bands rolling down the screen.
void stripes(float t, Frame& out) {
  constexpr float kBandPx = 8;
  uint8_t* p = out.rgb;
  for (int y = 0; y < kFrameSize; ++y) {
    for (int x = 0; x < kFrameSize; ++x, p += 3) {
      const float wave = y + 5 * fastSin(x * 0.09f + t * 0.7f) + 2 * fastSin(x * 0.23f - t * 0.4f);
      const float b = wave / kBandPx - t * 0.3f;
      const float i = floorf(b), f = b - i;
      // One-pixel soft edge between bands keeps them smooth on the LEDs.
      const float edge = smoothstep(0.0f, 1.0f / kBandPx, f);
      float a[3], c[3];
      palette((i - 1) / kPaletteSize, a);
      palette(i / kPaletteSize, c);
      float rgb[3];
      for (int k = 0; k < 3; ++k) rgb[k] = a[k] + (c[k] - a[k]) * edge;
      put(p, rgb, 0.9f);
    }
  }
}

using Scene = void (*)(float t, Frame& out);
constexpr Scene kScenes[] = {lavaBlob, plasma, spiral, rings, stripes};
constexpr int kSceneCount = sizeof(kScenes) / sizeof(kScenes[0]);

}  // namespace

void renderSeventies(Frame& out, uint32_t nowMs) {
  const float t = nowMs / 1000.0f;
  const uint32_t index = (nowMs / kSceneMs) % kSceneCount;
  const uint32_t intoScene = nowMs % kSceneMs;
  kScenes[index](t, out);

  // Cross-fade from the previous scene at the start of each one.
  if (intoScene >= kFadeMs || nowMs < kSceneMs) return;
  static Frame* previous = new Frame();  // heap (PSRAM), allocated on first fade
  kScenes[(index + kSceneCount - 1) % kSceneCount](t, *previous);
  const uint32_t mix = (uint32_t)(smoothstep(0.0f, 1.0f, intoScene / (float)kFadeMs) * 256);
  for (size_t i = 0; i < Frame::kBytes; ++i) {
    out.rgb[i] = (previous->rgb[i] * (256 - mix) + out.rgb[i] * mix) >> 8;
  }
}
