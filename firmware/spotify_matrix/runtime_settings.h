#pragma once

#include <Arduino.h>

#include <atomic>
#include <mutex>

// HUB75 panel tuning. Brightness, colour order and test pattern apply live;
// the timing fields need a DMA re-init, so changing them reboots the board.
struct PanelConfig {
  char colorOrder[4] = "RGB";  // source channel feeding the panel's R, G, B pins
  uint8_t brightness = 50;     // percent
  bool testPattern = false;
  bool clockPhase = true;
  uint8_t clockMHz = 10;      // 8, 10, 16 or 20
  uint8_t latchBlanking = 0;  // 0 = library default, else 1-4
  bool fm6126a = false;
  // Row addressing. 0 = standard 1/32 scan; 1 = 1/16 scan ("16S" four-scan);
  // 2 = 1/16 scan with swapped address bits (e.g. ICN2037BP 64x64).
  uint8_t scanMode = 0;
  uint8_t scanSegment = 0;   // 1/16 modes: pixels per data segment, 0 = full width
  bool scanSwapHalves = false;  // 1/16 modes: swap which half gets each band
  int8_t offsetX = 0;  // shifts the picture on the panel, pixels (wraps at the edges)
  int8_t offsetY = 0;
  // Bits per colour channel (4-8). Fewer bits draw faster and refresh
  // more often; 8 gives the smoothest dark gradients.
  uint8_t colorDepth = 8;

  bool timingDiffers(const PanelConfig& other) const {
    return clockPhase != other.clockPhase || clockMHz != other.clockMHz ||
           latchBlanking != other.latchBlanking || fm6126a != other.fm6126a ||
           scanMode != other.scanMode || colorDepth != other.colorDepth;
  }
};

// How the record is drawn; every field applies live.
struct DisplayConfig {
  bool showRim = true;      // dark outer lip of the record
  uint8_t textMode = 0;     // 0 off, 1 strip below, 2 around disc, 3 band, 4 box
  uint8_t textShow = 0;     // 0 all the time, 1 briefly after a song change (fades out)
  uint8_t textContent = 0;  // 0 "Song - Artist", 1 song, 2 artist
  uint8_t textFont = 0;     // index into TextLayer's font list
  uint8_t textPx = 5;       // capital letter height, pixels
  // Straight layouts: offset from the frame centre, pixels (+x right, +y up);
  // drift overrides it.
  static constexpr int kMaxTextOffset = 32;
  int8_t textX = 0;
  int8_t textY = 0;
  bool textDrift = false;
  // Synced lyrics in place of the song name, when the song has them.
  bool karaoke = false;
  uint8_t karaokeStyle = 1;  // 0 over the record, 1 full screen, 2 full screen tilted
  uint32_t karaokeColor = 0x40D0FF;  // full screen: colour sung words light up in, 0xRRGGBB
  bool karaokeRandom = false;        // full screen: a new random colour for each line
  // Nothing playing: 0 empty record, 1 70s scenes, 2 blank, 3 fish tank,
  // 4 orange glow, 5 uploaded image, 6 Hanukkiah.
  uint8_t idleMode = 0;
  uint8_t hanukkahNight = 1;  // 1-8: candles lit besides the shamash
  // Custom text shown instead of the song name while set (UTF-8, "" = none).
  static constexpr size_t kMessageSize = 121;
  char message[kMessageSize] = "";
};

// Settings adjustable at runtime (from the preview page) and persisted in NVS.
// Build-time values from config.h are the defaults until changed.
class RuntimeSettings {
 public:
  void begin();

  float rpm() const { return rpm_.load(); }
  // Clamps to [0, MATRIX_RPM_MAX] and persists; returns the stored value.
  float setRpm(float rpm);

  PanelConfig panel() const;
  // Validates and persists; returns true if a reboot is needed to apply it.
  bool setPanel(PanelConfig config);
  // Restores the build-time panel defaults; returns true if a reboot is needed.
  bool resetPanel();

  DisplayConfig display() const;
  // Validates and persists; returns the stored value.
  DisplayConfig setDisplay(DisplayConfig config);

 private:
  std::atomic<float> rpm_{0.0f};
  mutable std::mutex panelMutex_;  // guards panel_ and display_
  PanelConfig panel_;
  DisplayConfig display_;
};
