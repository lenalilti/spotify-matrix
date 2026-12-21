// Spotify Matrix firmware for the Waveshare ESP32-S3-RGB-Matrix board.
// Shows the current Spotify album art as a spinning record on a HUB75 panel.
// Settings live in the repo's .env; see README.md.

#include "config.h"
#include "frame.h"
#include "frame_presenter.h"
#include "idle_image.h"
#include "idle_scene.h"
#include "karaoke_view.h"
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
// Both accounts sign in through the same Spotify app; the first has priority.
SpotifyClient spotify(SPOTIFY_ACCOUNT_NAME, SPOTIFY_CLIENT_ID, SPOTIFY_CLIENT_SECRET,
                      SPOTIFY_REFRESH_TOKEN, MATRIX_ART_MIN_SOURCE_PX, "spotify");
SpotifyClient spotify2(SPOTIFY_ACCOUNT_NAME_2, SPOTIFY_CLIENT_ID, SPOTIFY_CLIENT_SECRET,
                       SPOTIFY_REFRESH_TOKEN_2, MATRIX_ART_MIN_SOURCE_PX, "spotify2");
IdleImage idleImage;
WifiLink wifi;
PreviewServer preview(playback, settings, idleImage, wifi);
FramePresenter presenter(matrix, settings, preview);
KaraokeView karaokeView;

constexpr int kMaxLines = RecordText::kMaxLines;
// Joins message lines when they share one line around the disc.
constexpr const char* kRingLineSeparator = "   ";

TextLayer textLines[kMaxLines];  // box: title then artist; messages: one per line
float lineScrollPx[kMaxLines] = {};
float lineScrollPxS[kMaxLines] = {};  // scroll speed per line; 0 = MATRIX_TEXT_SCROLL_PX_S
int lineCount = 0;

float angleDeg = 0.0f;
float textTurnDeg = 0.0f;  // around-disc text, clockwise
float driftPx = 0.0f;      // distance drifting text has travelled
uint32_t textShownMs = 0;  // when the text last changed (brief-show timer)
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

// DisplayConfig::textShow values.
enum TextShow : uint8_t { kShowAlways = 0, kShowBriefly = 1 };

// Brief text timeline: fade in (the box also slides up), hold for
// MATRIX_TEXT_POPUP_S, fade out. A custom message holds until it is cleared.
void briefAnimation(uint32_t sinceMs, bool hold, RecordText& text) {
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

// Long lines rest at their start for a moment, then scroll.
void advanceScroll(float elapsedMs) {
  if (millis() - textShownMs < MATRIX_TEXT_SCROLL_DELAY_MS) return;
  for (int i = 0; i < lineCount; ++i) {
    if (textLines[i].empty()) continue;
    const float pxPerS = lineScrollPxS[i] > 0 ? lineScrollPxS[i] : MATRIX_TEXT_SCROLL_PX_S;
    lineScrollPx[i] = fmodf(lineScrollPx[i] + pxPerS * elapsedMs / 1000.0f, textLines[i].period());
  }
}

// Splits text at line breaks into at most maxLines lines; returns the count.
int splitLines(const String& text, String* out, int maxLines) {
  int count = 0, start = 0;
  while (count < maxLines) {
    const int end = text.indexOf('\n', start);
    String line = text.substring(start, end < 0 ? text.length() : end);
    line.replace("\r", "");
    out[count++] = line;
    if (end < 0) break;
    start = end + 1;
  }
  return count;
}

// Lays out the given lines; a change restarts scrolling and the brief-show timer.
void setLines(const String* lines, int count, const DisplayConfig& display) {
  bool changed = count != lineCount;
  for (int i = 0; i < kMaxLines; ++i) {
    changed |= textLines[i].setText(i < count ? lines[i] : String(), display.textFont, display.textPx);
  }
  lineCount = count;
  if (changed) {
    for (float& scroll : lineScrollPx) scroll = 0;
    textShownMs = millis();
  }
}

// Karaoke applies while on and the song has synced lyrics.
bool karaokeActive(const DisplayConfig& display, const PlaybackSnapshot& snap) {
  return display.karaoke && snap.lyrics && !snap.lyrics->lines.empty();
}

// DisplayConfig::karaokeStyle values.
enum KaraokeStyle : uint8_t { kKaraokeOverRecord = 0, kKaraokeFull = 1, kKaraokeTilted = 2 };

int32_t karaokePositionMs(const PlaybackSnapshot& snap) {
  return (int32_t)snap.positionMs() + MATRIX_KARAOKE_OFFSET_MS;
}

// Karaoke: the line playing now, then the next one (dimmed). A long line
// scrolls fast enough to come round within its time. Returns the line count.
int karaokeLines(const PlaybackSnapshot& snap, TextPlacement placement, String* out) {
  const Lyrics& lyrics = *snap.lyrics;
  const PsramVector<LyricLine>& lines = lyrics.lines;
  const int32_t positionMs = karaokePositionMs(snap);
  const int index = snap.lyrics->indexAt(max<int32_t>(positionMs, 0));
  out[0] = index >= 0 ? lyrics.textOf(lines[index]) : String();
  out[1] = index + 1 < (int)lines.size() ? lyrics.textOf(lines[index + 1]) : String();

  lineScrollPxS[0] = 0;
  if (index >= 0 && index + 1 < (int)lines.size()) {
    const float lineS = (lines[index + 1].startMs - lines[index].startMs) / 1000.0f -
                        MATRIX_TEXT_SCROLL_DELAY_MS / 1000.0f;
    if (lineS > 0) lineScrollPxS[0] = textLines[0].period() / lineS;
  }
  // Around the disc only one line fits; show the next one during gaps.
  if (placement == TextPlacement::kAroundDisc) {
    if (out[0].isEmpty()) out[0] = out[1];
    return 1;
  }
  return 2;
}

// What to show: a message (one line per line break, or joined around the
// disc), else karaoke lyrics, else the song as title over artist in the box,
// or one line.
int buildLines(const DisplayConfig& display, const PlaybackSnapshot& snap, TextPlacement placement,
               String* out) {
  for (float& speed : lineScrollPxS) speed = 0;
  if (display.message[0] != '\0') {
    const int count = splitLines(String(display.message), out, kMaxLines);
    if (placement != TextPlacement::kAroundDisc) return count;
    for (int i = 1; i < count; ++i) out[0] += kRingLineSeparator + out[i];
    return 1;
  }
  if (karaokeActive(display, snap)) return karaokeLines(snap, placement, out);
  if (placement == TextPlacement::kPopup) {
    out[0] = snap.title;
    out[1] = snap.artist;
    return snap.artist.isEmpty() ? 1 : 2;
  }
  out[0] = trackLabel(snap, display.textContent);
  return 1;
}

RecordText recordText(const DisplayConfig& display) {
  RecordText text;
  for (int i = 0; i < lineCount; ++i) text.add(textLines[i], lineScrollPx[i]);
  text.ringAngleDeg = textTurnDeg;
  text.offsetX = display.textX;
  text.offsetY = display.textY;
  text.drift = display.textDrift;
  text.driftPx = driftPx;
  return text;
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
  const String lines[] = {"Wi-Fi: " + wifi.setupSsid(), "Password " + wifi.setupPassword()};
  for (float& speed : lineScrollPxS) speed = 0;
  setLines(lines, 2, display);
  RecordStyle style;
  style.text = TextPlacement::kPopup;
  // Always centred and still, so it is easy to read.
  DisplayConfig fixed = display;
  fixed.textX = fixed.textY = 0;
  fixed.textDrift = false;
  renderTextOverlay(style, recordText(fixed), frame);
}

void renderNextFrame(float elapsedMs, const PanelConfig& panel) {
  if (panel.testPattern) {
    renderTestPattern(frame);
    return;
  }
  if (wifi.setupMode()) {
    advanceScroll(elapsedMs);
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
  const bool karaoke = !hasMessage && karaokeActive(display, snap);
  // Full-screen karaoke replaces the record and the song text.
  if (karaoke && display.karaokeStyle != kKaraokeOverRecord) {
    KaraokeView::Style style;
    style.font = display.textFont;
    style.capPx = display.textPx;
    style.tilted = display.karaokeStyle == kKaraokeTilted;
    style.litColor = {(uint8_t)(display.karaokeColor >> 16), (uint8_t)(display.karaokeColor >> 8),
                      (uint8_t)display.karaokeColor};
    style.randomColor = display.karaokeRandom;
    karaokeView.render(snap.lyrics, karaokePositionMs(snap), elapsedMs, style, frame);
    lastPlacement = TextPlacement::kOff;  // re-show the song name afterwards
    return;
  }
  // Messages and lyrics need somewhere to show; the band is the plainest fallback.
  if ((hasMessage || karaoke) && style.text == TextPlacement::kOff) {
    style.text = TextPlacement::kBandOverDisc;
  }
  // Idle screens without a record have nothing to put the strip or ring around.
  const bool onRecord = snap.art || display.idleMode == kIdleEmptyRecord;
  if (!onRecord && (style.text == TextPlacement::kStripBelow ||
                    style.text == TextPlacement::kAroundDisc)) {
    style.text = TextPlacement::kBandOverDisc;
  }

  // Negative angle = clockwise spin; holds its position while paused.
  const float degreesPerMs = 360.0f * settings.rpm() / 60000.0f;
  if (snap.art && snap.isPlaying) {
    angleDeg = fmodf(angleDeg - degreesPerMs * elapsedMs, 360.0f);
    if (angleDeg < 0) angleDeg += 360.0f;
  }
  // Text around the disc turns at the record's speed, also over an idle
  // record, so long messages come round; at 0 RPM it scrolls instead.
  const bool turning = style.text == TextPlacement::kAroundDisc && degreesPerMs > 0;
  if (turning) textTurnDeg = fmodf(textTurnDeg + degreesPerMs * elapsedMs, 360.0f);
  if (display.textDrift) driftPx += MATRIX_TEXT_DRIFT_PX_S * elapsedMs / 1000.0f;

  if (style.text != TextPlacement::kOff) {
    String lines[kMaxLines];
    setLines(lines, buildLines(display, snap, style.text, lines), display);
    // A newly chosen layout also starts the text from the beginning.
    if (style.text != lastPlacement) {
      for (float& scroll : lineScrollPx) scroll = 0;
      textShownMs = millis();
    }
    if (!turning) advanceScroll(elapsedMs);
  }
  lastPlacement = style.text;

  RecordText text = recordText(display);
  text.dimAfterFirst = karaoke || (style.text == TextPlacement::kPopup && !hasMessage);
  // Messages and lyrics stay up; each lyric line still fades in.
  if (display.textShow == kShowBriefly) {
    briefAnimation(millis() - textShownMs, hasMessage || karaoke, text);
  }
  if (onRecord) {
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

  std::vector<SpotifyClient*> accounts;
  for (SpotifyClient* client : {&spotify, &spotify2}) {
    client->begin();
    if (client->configured()) accounts.push_back(client);
  }
  if (!accounts.empty()) {
    startSpotifyPoller(accounts, playback,
                       {MATRIX_POLL_SECONDS * 1000UL, MATRIX_IDLE_POLL_SECONDS * 1000UL,
                        MATRIX_SLEEP_POLL_SECONDS * 1000UL, MATRIX_SLEEP_AFTER_SECONDS * 1000UL},
                       [] { return settings.display().karaoke; });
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
