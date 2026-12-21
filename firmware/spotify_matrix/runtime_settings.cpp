#include "runtime_settings.h"

#include <Preferences.h>

#include "config.h"
#include "log.h"
#include "text_layer.h"

namespace {

constexpr const char* kPrefsNamespace = "settings";
constexpr const char* kKeyRpm = "rpm";
constexpr const char* kKeyColorOrder = "p_order";
constexpr const char* kKeyBrightness = "p_bright";
constexpr const char* kKeyTestPattern = "p_test";
constexpr const char* kKeyClockPhase = "p_phase";
constexpr const char* kKeyClockMHz = "p_mhz";
constexpr const char* kKeyLatchBlanking = "p_latch";
constexpr const char* kKeyFm6126a = "p_fm6126a";
constexpr const char* kKeyScanMode = "p_scan";
constexpr const char* kKeyScanSegment = "p_seg";
constexpr const char* kKeyScanSwap = "p_swap";
constexpr const char* kKeyOffsetX = "p_offx";
constexpr const char* kKeyOffsetY = "p_offy";
constexpr int kMaxOffset = 8;
constexpr const char* kKeyShowRim = "d_rim";
constexpr const char* kKeyTextMode = "d_text";
constexpr const char* kKeyTextShow = "d_show";
constexpr const char* kKeyTextContent = "d_content";
constexpr const char* kKeyTextFont = "d_font";
constexpr const char* kKeyTextPx = "d_px";
constexpr const char* kKeyTextX = "d_tx";
constexpr const char* kKeyTextY = "d_ty";
constexpr const char* kKeyTextDrift = "d_drift";
constexpr const char* kKeyKaraoke = "d_karaoke";
constexpr const char* kKeyKaraokeStyle = "d_kstyle";
constexpr const char* kKeyKaraokeColor = "d_kcolor";
constexpr const char* kKeyKaraokeRandom = "d_krandom";
constexpr const char* kKeyIdleMode = "d_idle";
constexpr const char* kKeyMessage = "d_msg";
constexpr const char* kKeyHanukkahNight = "d_night";
constexpr const char* kKeyColorDepth = "p_depth";
constexpr uint8_t kTextModeCount = 5;
constexpr uint8_t kTextShowCount = 2;
constexpr uint8_t kTextModeBox = 4;
constexpr uint8_t kTextShowBriefly = 1;
constexpr uint8_t kTextContentCount = 3;
constexpr uint8_t kIdleModeCount = 7;
constexpr uint8_t kKaraokeStyleCount = 3;

DisplayConfig sanitize(DisplayConfig c) {
  if (c.textMode >= kTextModeCount) c.textMode = 0;
  if (c.textContent >= kTextContentCount) c.textContent = 0;
  if (c.textShow >= kTextShowCount) c.textShow = 0;
  if (c.idleMode >= kIdleModeCount) c.idleMode = 0;
  if (c.karaokeStyle >= kKaraokeStyleCount) c.karaokeStyle = 0;
  c.karaokeColor &= 0xFFFFFF;
  c.hanukkahNight = constrain(c.hanukkahNight, 1, 8);
  if (c.textFont >= TextLayer::fontCount()) c.textFont = 0;
  c.textPx = constrain(c.textPx, TextLayer::kMinCapPx, TextLayer::kMaxCapPx);
  c.textX = constrain(c.textX, -DisplayConfig::kMaxTextOffset, DisplayConfig::kMaxTextOffset);
  c.textY = constrain(c.textY, -DisplayConfig::kMaxTextOffset, DisplayConfig::kMaxTextOffset);
  return c;
}

bool isValidColorOrder(const char* order) {
  if (strlen(order) != 3) return false;
  return strchr(order, 'R') && strchr(order, 'G') && strchr(order, 'B');
}

uint8_t nearestClockMHz(int mhz) {
  static constexpr uint8_t kSupported[] = {8, 10, 16, 20};
  uint8_t best = kSupported[0];
  for (uint8_t option : kSupported) {
    if (abs(option - mhz) < abs(best - mhz)) best = option;
  }
  return best;
}

PanelConfig sanitize(PanelConfig c) {
  if (!isValidColorOrder(c.colorOrder)) strcpy(c.colorOrder, "RGB");
  c.brightness = min<uint8_t>(c.brightness, 100);
  c.clockMHz = nearestClockMHz(c.clockMHz);
  c.latchBlanking = min<uint8_t>(c.latchBlanking, 4);
  c.scanMode = min<uint8_t>(c.scanMode, 2);
  if (c.scanSegment != 8 && c.scanSegment != 16 && c.scanSegment != 32) c.scanSegment = 0;
  c.offsetX = constrain(c.offsetX, -kMaxOffset, kMaxOffset);
  c.offsetY = constrain(c.offsetY, -kMaxOffset, kMaxOffset);
  c.colorDepth = constrain(c.colorDepth, 4, 8);
  return c;
}

PanelConfig buildDefaults() {
  PanelConfig c;
  strlcpy(c.colorOrder, MATRIX_COLOR_ORDER, sizeof(c.colorOrder));
  c.brightness = MATRIX_BRIGHTNESS;
  c.testPattern = MATRIX_TEST_PATTERN;
  c.clockPhase = MATRIX_CLOCK_PHASE;
  c.clockMHz = MATRIX_CLOCK_MHZ;
  c.latchBlanking = MATRIX_LATCH_BLANKING;
  c.fm6126a = MATRIX_DRIVER_FM6126A;
  c.scanMode = MATRIX_SCAN_MODE;
  c.scanSegment = MATRIX_SCAN_SEGMENT;
  c.scanSwapHalves = MATRIX_SCAN_SWAP_HALVES;
  c.offsetX = MATRIX_OFFSET_X;
  c.offsetY = MATRIX_OFFSET_Y;
  c.colorDepth = MATRIX_COLOR_DEPTH_BITS;
  return sanitize(c);
}

}  // namespace

void RuntimeSettings::begin() {
  const PanelConfig defaults = buildDefaults();
  Preferences prefs;
  prefs.begin(kPrefsNamespace, false);
  const float storedRpm = prefs.getFloat(kKeyRpm, (float)MATRIX_RPM);
  rpm_ = isfinite(storedRpm) ? constrain(storedRpm, 0.0f, (float)MATRIX_RPM_MAX) : (float)MATRIX_RPM;

  PanelConfig c;
  prefs.getString(kKeyColorOrder, defaults.colorOrder).toCharArray(c.colorOrder, sizeof(c.colorOrder));
  c.brightness = prefs.getUChar(kKeyBrightness, defaults.brightness);
  c.testPattern = prefs.getBool(kKeyTestPattern, defaults.testPattern);
  c.clockPhase = prefs.getBool(kKeyClockPhase, defaults.clockPhase);
  c.clockMHz = prefs.getUChar(kKeyClockMHz, defaults.clockMHz);
  c.latchBlanking = prefs.getUChar(kKeyLatchBlanking, defaults.latchBlanking);
  c.fm6126a = prefs.getBool(kKeyFm6126a, defaults.fm6126a);
  c.scanMode = prefs.getUChar(kKeyScanMode, defaults.scanMode);
  c.scanSegment = prefs.getUChar(kKeyScanSegment, defaults.scanSegment);
  c.scanSwapHalves = prefs.getBool(kKeyScanSwap, defaults.scanSwapHalves);
  c.offsetX = prefs.getChar(kKeyOffsetX, defaults.offsetX);
  c.offsetY = prefs.getChar(kKeyOffsetY, defaults.offsetY);
  c.colorDepth = prefs.getUChar(kKeyColorDepth, defaults.colorDepth);

  DisplayConfig d;
  d.showRim = prefs.getBool(kKeyShowRim, MATRIX_SHOW_RIM);
  d.textMode = prefs.getUChar(kKeyTextMode, MATRIX_TEXT_MODE);
  d.textContent = prefs.getUChar(kKeyTextContent, MATRIX_TEXT_CONTENT);
  // The box used to always fade out; keep that for boards saved before this setting.
  const uint8_t showDefault = d.textMode == kTextModeBox ? kTextShowBriefly : MATRIX_TEXT_SHOW;
  d.textShow = prefs.getUChar(kKeyTextShow, showDefault);
  d.textFont = prefs.getUChar(kKeyTextFont, MATRIX_TEXT_FONT);
  d.textPx = prefs.getUChar(kKeyTextPx, MATRIX_TEXT_PX);
  d.textX = prefs.getChar(kKeyTextX, MATRIX_TEXT_X);
  d.textY = prefs.getChar(kKeyTextY, MATRIX_TEXT_Y);
  d.textDrift = prefs.getBool(kKeyTextDrift, MATRIX_TEXT_DRIFT);
  d.karaoke = prefs.getBool(kKeyKaraoke, MATRIX_KARAOKE);
  d.karaokeStyle = prefs.getUChar(kKeyKaraokeStyle, MATRIX_KARAOKE_STYLE);
  d.karaokeColor = prefs.getUInt(kKeyKaraokeColor, MATRIX_KARAOKE_COLOR);
  d.karaokeRandom = prefs.getBool(kKeyKaraokeRandom, MATRIX_KARAOKE_RANDOM_COLOR);
  d.idleMode = prefs.getUChar(kKeyIdleMode, MATRIX_IDLE_MODE);
  d.hanukkahNight = prefs.getUChar(kKeyHanukkahNight, MATRIX_HANUKKAH_NIGHT);
  prefs.getString(kKeyMessage, "").toCharArray(d.message, sizeof(d.message));
  prefs.end();

  panel_ = sanitize(c);
  display_ = sanitize(d);
  LOG("settings: rpm %.1f, panel order %s, %u%%, %u MHz, phase %d, latch %u, fm6126a %d, test %d, scan %u/%u/%d",
      rpm_.load(), panel_.colorOrder, panel_.brightness, panel_.clockMHz, panel_.clockPhase,
      panel_.latchBlanking, panel_.fm6126a, panel_.testPattern, panel_.scanMode,
      panel_.scanSegment, panel_.scanSwapHalves);
}

float RuntimeSettings::setRpm(float rpm) {
  if (!isfinite(rpm)) rpm = rpm_.load();  // "nan" would slip past constrain()
  rpm = constrain(rpm, 0.0f, (float)MATRIX_RPM_MAX);
  rpm_ = rpm;
  Preferences prefs;
  prefs.begin(kPrefsNamespace, false);
  prefs.putFloat(kKeyRpm, rpm);
  prefs.end();
  LOG("settings: rpm set to %.1f", rpm);
  return rpm;
}

PanelConfig RuntimeSettings::panel() const {
  std::lock_guard<std::mutex> lock(panelMutex_);
  return panel_;
}

bool RuntimeSettings::setPanel(PanelConfig config) {
  config = sanitize(config);
  bool needsReboot;
  {
    std::lock_guard<std::mutex> lock(panelMutex_);
    needsReboot = config.timingDiffers(panel_);
    panel_ = config;
  }

  Preferences prefs;
  prefs.begin(kPrefsNamespace, false);
  prefs.putString(kKeyColorOrder, config.colorOrder);
  prefs.putUChar(kKeyBrightness, config.brightness);
  prefs.putBool(kKeyTestPattern, config.testPattern);
  prefs.putBool(kKeyClockPhase, config.clockPhase);
  prefs.putUChar(kKeyClockMHz, config.clockMHz);
  prefs.putUChar(kKeyLatchBlanking, config.latchBlanking);
  prefs.putBool(kKeyFm6126a, config.fm6126a);
  prefs.putUChar(kKeyScanMode, config.scanMode);
  prefs.putUChar(kKeyScanSegment, config.scanSegment);
  prefs.putBool(kKeyScanSwap, config.scanSwapHalves);
  prefs.putChar(kKeyOffsetX, config.offsetX);
  prefs.putChar(kKeyOffsetY, config.offsetY);
  prefs.putUChar(kKeyColorDepth, config.colorDepth);
  prefs.end();

  LOG("settings: panel updated%s", needsReboot ? " (timing changed, rebooting)" : "");
  return needsReboot;
}

bool RuntimeSettings::resetPanel() {
  LOG("settings: panel reset to defaults");
  return setPanel(buildDefaults());
}

DisplayConfig RuntimeSettings::display() const {
  std::lock_guard<std::mutex> lock(panelMutex_);
  return display_;
}

DisplayConfig RuntimeSettings::setDisplay(DisplayConfig config) {
  config = sanitize(config);
  {
    std::lock_guard<std::mutex> lock(panelMutex_);
    display_ = config;
  }
  Preferences prefs;
  prefs.begin(kPrefsNamespace, false);
  prefs.putBool(kKeyShowRim, config.showRim);
  prefs.putUChar(kKeyTextMode, config.textMode);
  prefs.putUChar(kKeyTextContent, config.textContent);
  prefs.putUChar(kKeyTextShow, config.textShow);
  prefs.putUChar(kKeyTextFont, config.textFont);
  prefs.putUChar(kKeyTextPx, config.textPx);
  prefs.putChar(kKeyTextX, config.textX);
  prefs.putChar(kKeyTextY, config.textY);
  prefs.putBool(kKeyTextDrift, config.textDrift);
  prefs.putBool(kKeyKaraoke, config.karaoke);
  prefs.putUChar(kKeyKaraokeStyle, config.karaokeStyle);
  prefs.putUInt(kKeyKaraokeColor, config.karaokeColor);
  prefs.putBool(kKeyKaraokeRandom, config.karaokeRandom);
  prefs.putUChar(kKeyIdleMode, config.idleMode);
  prefs.putUChar(kKeyHanukkahNight, config.hanukkahNight);
  prefs.putString(kKeyMessage, config.message);
  prefs.end();
  LOG("settings: display rim %d, text mode %u, show %u, content %u, font %u, %u px, at %d,%d, drift %d, karaoke %d",
      config.showRim, config.textMode, config.textShow, config.textContent, config.textFont, config.textPx,
      config.textX, config.textY, config.textDrift, config.karaoke);
  return config;
}
