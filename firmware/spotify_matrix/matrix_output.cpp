#include "matrix_output.h"

#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <ESP32-HUB75-VirtualMatrixPanel_T.hpp>

#include "config.h"
#include "log.h"

namespace {

constexpr uint8_t kScanStandard = 0;
constexpr uint8_t kScanSixteen = 1;
constexpr uint8_t kScanSixteenBitSwap = 2;

HUB75_I2S_CFG::clk_speed toClockSpeed(uint8_t mhz) {
  switch (mhz) {
    case 8: return HUB75_I2S_CFG::HZ_8M;
    case 16: return HUB75_I2S_CFG::HZ_16M;
    case 20: return HUB75_I2S_CFG::HZ_20M;
    default: return HUB75_I2S_CFG::HZ_10M;
  }
}

uint8_t channelIndex(char letter) { return letter == 'G' ? 1 : letter == 'B' ? 2 : 0; }

// Maps a visible pixel to its position in the DMA buffer. 1/16-scan panels
// are driven as a folded (2 * W) x (H / 2) panel; the library's four-scan
// maths does the unfolding.
VirtualCoords mapPixel(int x, int y, uint8_t scanMode, uint8_t segment, bool swapHalves) {
  VirtualCoords c;
  c.x = x;
  c.y = y;
  if (scanMode == kScanStandard) return c;

  const uint8_t flags = swapHalves ? FOUR_SCAN_SWAP_BLOCKS : FOUR_SCAN_NONE;
  if (scanMode == kScanSixteenBitSwap) {
    // Same address-bit swap as the library's FourScan64pxBitSwapMapping.
    if ((c.y & 8) != ((c.y & 16) >> 1)) c.y = ((c.y & 0b11000) ^ 0b11000) + (c.y & 0b11100111);
    return hub75_detail::applyFourScanMath(c, MATRIX_PANEL_WIDTH, MATRIX_PANEL_HEIGHT, segment,
                                           flags, 32);
  }
  return hub75_detail::applyFourScanMath(c, MATRIX_PANEL_WIDTH, MATRIX_PANEL_HEIGHT, segment,
                                         flags, 0);
}

}  // namespace

bool MatrixOutput::begin(const PanelConfig& config) {
  if (!MATRIX_PANEL_ENABLED) {
    LOG("panel: disabled by MATRIX_PANEL_ENABLED=0");
    return false;
  }

  scanMode_ = config.scanMode;
  const bool folded = scanMode_ != kScanStandard;
  // 1/16-scan panels have no E line (often tied to GND), so leave that pin unused.
  HUB75_I2S_CFG::i2s_pins pins = {
      MATRIX_PIN_R1, MATRIX_PIN_G1, MATRIX_PIN_B1, MATRIX_PIN_R2, MATRIX_PIN_G2,
      MATRIX_PIN_B2, MATRIX_PIN_A,  MATRIX_PIN_B,  MATRIX_PIN_C,  MATRIX_PIN_D,
      folded ? (int8_t)-1 : (int8_t)MATRIX_PIN_E, MATRIX_PIN_LAT, MATRIX_PIN_OE, MATRIX_PIN_CLK};
  const uint16_t dmaWidth = folded ? MATRIX_PANEL_WIDTH * 2 : MATRIX_PANEL_WIDTH;
  const uint16_t dmaHeight = folded ? MATRIX_PANEL_HEIGHT / 2 : MATRIX_PANEL_HEIGHT;
  HUB75_I2S_CFG cfg(dmaWidth, dmaHeight, MATRIX_CHAIN_LENGTH, pins,
                    config.fm6126a ? HUB75_I2S_CFG::FM6126A : HUB75_I2S_CFG::SHIFTREG,
                    HUB75_I2S_CFG::TYPE138,
                    true,  // double buffer: draw to the back buffer, then flip
                    toClockSpeed(config.clockMHz), config.latchBlanking, config.clockPhase);
  cfg.setPixelColorDepthBits(config.colorDepth);

  auto* panel = new MatrixPanel_I2S_DMA(cfg);
  if (!panel->begin()) {
    LOG("panel: DMA init failed, continuing without panel output");
    delete panel;
    return false;
  }
  panel_ = panel;
  history_[0] = new Frame();  // PSRAM
  history_[1] = new Frame();
  apply(config);
  panel_->clearScreen();
  LOG("panel: %dx%d (DMA %ux%u, scan mode %u), %u MHz, phase %d, latch %u, %u-bit colour, %s",
      MATRIX_PANEL_WIDTH, MATRIX_PANEL_HEIGHT, dmaWidth, dmaHeight, scanMode_, config.clockMHz,
      config.clockPhase, cfg.latch_blanking, config.colorDepth,
      config.fm6126a ? "FM6126A" : "shift register");
  return true;
}

void MatrixOutput::apply(const PanelConfig& config) {
  for (int i = 0; i < 3; ++i) channelMap_[i] = channelIndex(config.colorOrder[i]);
  if (memcmp(channelMap_, mappedChannels_, sizeof(channelMap_)) != 0) {
    memcpy(mappedChannels_, channelMap_, sizeof(channelMap_));
    forgetHistory();  // every pixel's colour changes
  }
  if (config.scanSegment != mappedSegment_ || config.scanSwapHalves != mappedSwap_ ||
      config.offsetX != mappedOffsetX_ || config.offsetY != mappedOffsetY_) {
    rebuildPixelMap(config);
  }
  if (panel_ && config.brightness != brightness_) {
    brightness_ = config.brightness;
    panel_->setBrightness8(brightness_ * 255 / 100);
  }
}

void MatrixOutput::rebuildPixelMap(const PanelConfig& config) {
  pixelMap_.resize(kFrameSize * kFrameSize);
  for (int y = 0; y < kFrameSize; ++y) {
    for (int x = 0; x < kFrameSize; ++x) {
      // Wrap so every panel pixel is still written each frame (no stale columns).
      const int px = (x + config.offsetX + kFrameSize) % kFrameSize;
      const int py = (y + config.offsetY + kFrameSize) % kFrameSize;
      const VirtualCoords c = mapPixel(px, py, scanMode_, config.scanSegment, config.scanSwapHalves);
      pixelMap_[y * kFrameSize + x] = {c.x, c.y};
    }
  }
  mappedSegment_ = config.scanSegment;
  mappedSwap_ = config.scanSwapHalves;
  mappedOffsetX_ = config.offsetX;
  mappedOffsetY_ = config.offsetY;
  forgetHistory();  // pixels moved
}

void MatrixOutput::show(const Frame& frame) {
  if (!panel_) return;
  // Writing a pixel into the DMA buffer is the slow part, so only write the
  // ones that differ from what this buffer already shows.
  Frame& previous = *history_[backBuffer_];
  const bool valid = historyValid_[backBuffer_];
  const uint8_t r = channelMap_[0], g = channelMap_[1], b = channelMap_[2];
  const uint8_t* p = frame.rgb;
  const uint8_t* old = previous.rgb;
  const Point* target = pixelMap_.data();
  for (int i = 0; i < kFrameSize * kFrameSize; ++i, p += 3, old += 3, ++target) {
    if (valid && p[0] == old[0] && p[1] == old[1] && p[2] == old[2]) continue;
    panel_->drawPixelRGB888(target->x, target->y, p[r], p[g], p[b]);
  }
  memcpy(previous.rgb, frame.rgb, Frame::kBytes);
  historyValid_[backBuffer_] = true;
  panel_->flipDMABuffer();
  backBuffer_ ^= 1;
}
