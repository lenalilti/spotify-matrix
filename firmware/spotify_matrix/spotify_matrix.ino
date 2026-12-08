// Spotify Matrix firmware for the Waveshare ESP32-S3-RGB-Matrix board.
// Shows the current Spotify album art as a spinning record on a HUB75 panel.
// Settings live in the repo's .env; see README.md.

#include "config.h"
#include "frame.h"
#include "frame_presenter.h"
#include "idle_image.h"
#include "idle_scene.h"
#include "log.h"
#include "matrix_output.h"
#include "playback_state.h"
#include "preview_server.h"
#include "record_renderer.h"
#include "runtime_settings.h"
#include "spotify_client.h"
#include "spotify_poller.h"
#include "text_layer.h"
#include "wifi_link.h"

namespace {

constexpr uint32_t kSerialBaud = 115200;
constexpr uint32_t kSerialWaitMs = 1500;  // time to open a monitor after reset
constexpr uint32_t kFrameIntervalUs = 1000000UL / MATRIX_FPS;
// DisplayConfig::idleMode values.
enum IdleMode : uint8_t {
  kIdleEmptyRecord = 0,
  kIdleSeventies = 1,
  kIdleBlank = 2,
  kIdleFishTank = 3,
  kIdleOrangeBlob = 4,
  kIdleImage = 5,
  kIdleHanukkiah = 6,
};

Frame frame;
MatrixOutput matrix;
PlaybackState playback;
RuntimeSettings settings;
SpotifyClient spotify(SPOTIFY_CLIENT_ID, SPOTIFY_CLIENT_SECRET, SPOTIFY_REFRESH_TOKEN,
                      MATRIX_ART_MIN_SOURCE_PX);
IdleImage idleImage;
WifiLink wifi;
PreviewServer preview(playback, settings, idleImage, wifi);
FramePresenter presenter(matrix, settings, preview);

TextLayer trackText;   // the name; the title in pop-up mode
TextLayer artistText;  // pop-up mode only

float angleDeg = 0.0f;
float textScrollPx = 0.0f;
float artistScrollPx = 0.0f;
uint32_t textShownMs = 0;  // when the name last changed (pop-up timer)
TextPlacement lastPlacement = TextPlacement::kOff;
uint32_t nextFrameUs = 0;
uint32_t lastFrameUs = 0;

// Track name text for the chosen content option (see MATRIX_TEXT_CONTENT).
String trackLabel(const PlaybackSnapshot& snap, uint8_t content) {
  switch (content) {
    case 1: return snap.title;
    case 2: return snap.artist;
    default:
      if (snap.artist.isEmpty()) return snap.title;
      return snap.title + " - " + snap.artist;
  }
}

// Pop-up timeline: slide up and fade in, hold for MATRIX_TEXT_POPUP_S, fade out.
// A custom message holds until it is cleared.
void popupAnimation(uint32_t sinceMs, bool hold, RecordText& text) {
  constexpr uint32_t kHoldMs = MATRIX_TEXT_POPUP_S * 1000UL;
  if (sinceMs < MATRIX_TEXT_ENTER_MS) {
    const float t = sinceMs / (float)MATRIX_TEXT_ENTER_MS;
    const float eased = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);  // ease-out cubic
    text.opacity = eased;
    text.slidePx = (1.0f - eased) * MATRIX_TEXT_ENTER_SLIDE_PX;
  } else if (hold || sinceMs < kHoldMs) {
    text.opacity = 1.0f;
  } else if (sinceMs < kHoldMs + MATRIX_TEXT_FADE_MS) {
    text.opacity = 1.0f - (sinceMs - kHoldMs) / (float)MATRIX_TEXT_FADE_MS;
  } else {
    text.opacity = 0.0f;
  }
}

// Long names rest at their start for a moment, then scroll.
void advanceScroll(float& scrollPx, const TextLayer& layer, float elapsedMs) {
  if (layer.empty() || millis() - textShownMs < MATRIX_TEXT_SCROLL_DELAY_MS) return;
  scrollPx = fmodf(scrollPx + MATRIX_TEXT_SCROLL_PX_S * elapsedMs / 1000.0f, layer.period());
}

// Full-screen idle choices (the empty record is drawn by renderRecord).
void renderIdleBackground(const DisplayConfig& display) {
  const uint32_t now = millis();
  switch (display.idleMode) {
    case kIdleSeventies: renderSeventies(frame, now); break;
    case kIdleFishTank: renderFishTank(frame, now); break;
    case kIdleOrangeBlob: renderOrangeBlob(frame, now); break;
    case kIdleHanukkiah: renderHanukkiah(frame, now, display.hanukkahNight); break;
    case kIdleImage:
      if (!idleImage.draw(frame)) frame.fill({0, 0, 0});
      break;
    default: frame.fill({0, 0, 0}); break;
  }
}

// Setup mode: the network to join and its password, so only someone at the
// panel can connect.
void renderWifiSetup(const DisplayConfig& display) {
  frame.fill({0, 0, 0});
  trackText.setText("Wi-Fi: " + wifi.setupSsid(), display.textFont, display.textPx);
  artistText.setText("Password " + wifi.setupPassword(), display.textFont, display.textPx);
  RecordStyle style;
  style.text = TextPlacement::kPopup;
  RecordText text;
  text.line = &trackText;
  text.subLine = &artistText;
  text.scrollPx = textScrollPx;
  text.subScrollPx = artistScrollPx;
  renderTextOverlay(style, text, frame);
}

void renderNextFrame(float elapsedMs, const PanelConfig& panel) {
  if (panel.testPattern) {
    renderTestPattern(frame);
    return;
  }
  if (wifi.setupMode()) {
    textScrollPx += MATRIX_TEXT_SCROLL_PX_S * elapsedMs / 1000.0f;
    artistScrollPx = textScrollPx;
    renderWifiSetup(settings.display());
    lastPlacement = TextPlacement::kOff;  // re-show the song name afterwards
    return;
  }

  const DisplayConfig display = settings.display();
  RecordStyle style;
  style.rim = display.showRim;
  style.text = static_cast<TextPlacement>(display.textMode);

  const PlaybackSnapshot snap = playback.get();
  const bool hasMessage = display.message[0] != '\0';
  // A message needs somewhere to show; the band is the plainest fallback.
  if (hasMessage && style.text == TextPlacement::kOff) style.text = TextPlacement::kBandOverDisc;

  // Negative angle = clockwise spin; holds its position while paused.
  if (snap.art && snap.isPlaying) {
    const float degreesPerMs = 360.0f * settings.rpm() / 60000.0f;
    angleDeg = fmodf(angleDeg - degreesPerMs * elapsedMs, 360.0f);
    if (angleDeg < 0) angleDeg += 360.0f;
  }
  if (style.text != TextPlacement::kOff) {
    const bool popup = style.text == TextPlacement::kPopup;
    // A message replaces the name. Otherwise the pop-up shows title over artist
    // and other layouts one line per the content setting.
    const String line = hasMessage ? String(display.message)
                        : popup    ? snap.title
                                   : trackLabel(snap, display.textContent);
    const String subLine = popup && !hasMessage ? snap.artist : String();
    bool changed = trackText.setText(line, display.textFont, display.textPx);
    changed |= artistText.setText(subLine, display.textFont, display.textPx);
    // A new name (or newly chosen layout) starts at the beginning and restarts the pop-up.
    if (changed || style.text != lastPlacement) {
      textScrollPx = artistScrollPx = 0;
      textShownMs = millis();
    }
    advanceScroll(textScrollPx, trackText, elapsedMs);
    advanceScroll(artistScrollPx, artistText, elapsedMs);
  }
  lastPlacement = style.text;

  RecordText text;
  text.line = &trackText;
  text.scrollPx = textScrollPx;
  if (style.text == TextPlacement::kPopup) {
    text.subLine = &artistText;
    text.subScrollPx = artistScrollPx;
    popupAnimation(millis() - textShownMs, hasMessage, text);
  }
  if (snap.art || display.idleMode == kIdleEmptyRecord) {
    renderRecord(snap.art.get(), angleDeg, style, text, frame);
  } else {
    renderIdleBackground(display);
    renderTextOverlay(style, text, frame);
  }
}

}  // namespace

void setup() {
  Serial.begin(kSerialBaud);
  // Never wait on the USB serial port: without a PC reading it, logging must
  // not stall the board.
  Serial.setTxTimeoutMs(0);
  const uint32_t serialStart = millis();
  while (!Serial && millis() - serialStart < kSerialWaitMs) delay(10);

  LOG("Spotify Matrix starting (PSRAM %u KB free)", (unsigned)(ESP.getFreePsram() / 1024));
  settings.begin();
  idleImage.begin();
  matrix.begin(settings.panel());
  renderRecord(nullptr, 0, RecordStyle{}, RecordText{}, frame);
  matrix.show(frame);

  wifi.begin(WIFI_SSID, WIFI_PASSWORD, MATRIX_HOSTNAME, MATRIX_WIFI_CONNECT_TIMEOUT_S * 1000);
  // Start even if Wi-Fi is still connecting: the server answers once it is up.
  if (MATRIX_PREVIEW_ENABLED) preview.begin();
  // From here on only the presenter task touches the panel.
  presenter.begin();

  spotify.begin();
  if (spotify.configured()) {
    startSpotifyPoller(spotify, playback,
                       {MATRIX_POLL_SECONDS * 1000UL, MATRIX_IDLE_POLL_SECONDS * 1000UL,
                        MATRIX_SLEEP_POLL_SECONDS * 1000UL, MATRIX_SLEEP_AFTER_SECONDS * 1000UL});
  } else {
    LOG("spotify: credentials missing in .env (client id/secret/refresh token), showing idle");
    playback.setHealth({SpotifyLink::kError, "credentials missing in .env"});
  }
}

void loop() {
  const uint32_t now = micros();
  if ((int32_t)(now - nextFrameUs) < 0) {
    delay(1);  // yield; frame interval is >= ~10 ms at sane FPS
    return;
  }
  // Fixed schedule avoids drift; skip ahead if we fell behind.
  nextFrameUs += kFrameIntervalUs;
  if ((int32_t)(now - nextFrameUs) > (int32_t)kFrameIntervalUs) nextFrameUs = now + kFrameIntervalUs;

  const float elapsedMs = lastFrameUs ? (now - lastFrameUs) / 1000.0f : 0.0f;
  lastFrameUs = now;
  const PanelConfig panel = settings.panel();
  renderNextFrame(elapsedMs, panel);
  // Hands the frame to the other core and returns, so the next one renders
  // while this one is written to the panel.
  presenter.submit(frame, micros() - now);
}
