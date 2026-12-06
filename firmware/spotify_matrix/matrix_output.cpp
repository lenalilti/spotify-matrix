#include "matrix_output.h"

#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>

#include "config.h"
#include "log.h"

bool MatrixOutput::begin() {
  if (!MATRIX_PANEL_ENABLED) {
    LOG("panel: disabled by MATRIX_PANEL_ENABLED=0");
    return false;
  }

  HUB75_I2S_CFG::i2s_pins pins = {
      MATRIX_PIN_R1, MATRIX_PIN_G1, MATRIX_PIN_B1, MATRIX_PIN_R2, MATRIX_PIN_G2,
      MATRIX_PIN_B2, MATRIX_PIN_A,  MATRIX_PIN_B,  MATRIX_PIN_C,  MATRIX_PIN_D,
      MATRIX_PIN_E,  MATRIX_PIN_LAT, MATRIX_PIN_OE, MATRIX_PIN_CLK};
  HUB75_I2S_CFG cfg(MATRIX_PANEL_WIDTH, MATRIX_PANEL_HEIGHT, MATRIX_CHAIN_LENGTH, pins);
  cfg.double_buff = true;  // draw to the back buffer, then flip: no tearing
  cfg.clkphase = MATRIX_CLOCK_PHASE;
  if (MATRIX_DRIVER_FM6126A) cfg.driver = HUB75_I2S_CFG::FM6126A;

  auto* panel = new MatrixPanel_I2S_DMA(cfg);
  if (!panel->begin()) {
    LOG("panel: DMA init failed, continuing without panel output");
    delete panel;
    return false;
  }
  panel->setBrightness8(constrain(MATRIX_BRIGHTNESS, 0, 100) * 255 / 100);
  panel->clearScreen();
  panel_ = panel;
  LOG("panel: %dx%d ready, brightness %d%%", MATRIX_PANEL_WIDTH, MATRIX_PANEL_HEIGHT,
      MATRIX_BRIGHTNESS);
  return true;
}

void MatrixOutput::show(const Frame& frame) {
  if (!panel_) return;
  const uint8_t* p = frame.rgb;
  for (int y = 0; y < kFrameSize; ++y) {
    for (int x = 0; x < kFrameSize; ++x, p += 3) panel_->drawPixelRGB888(x, y, p[0], p[1], p[2]);
  }
  panel_->flipDMABuffer();
}
