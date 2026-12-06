// Spotify Matrix firmware for the Waveshare ESP32-S3-RGB-Matrix board.
// Shows the current Spotify album art as a spinning record on a HUB75 panel.
// Settings live in the repo's .env; see README.md.

#include "config.h"
#include "frame.h"
#include "log.h"
#include "matrix_output.h"
#include "playback_state.h"
#include "preview_server.h"
#include "record_renderer.h"
#include "spotify_client.h"
#include "spotify_poller.h"
#include "wifi_link.h"

namespace {

constexpr uint32_t kSerialBaud = 115200;
constexpr uint32_t kSerialWaitMs = 1500;  // time to open a monitor after reset
constexpr uint32_t kFrameIntervalMs = 1000 / MATRIX_FPS;
constexpr float kDegreesPerMs = 360.0f * MATRIX_RPM / 60000.0f;

Frame frame;
MatrixOutput matrix;
PlaybackState playback;
SpotifyClient spotify(SPOTIFY_CLIENT_ID, SPOTIFY_CLIENT_SECRET, SPOTIFY_REFRESH_TOKEN,
                      MATRIX_ART_MIN_SOURCE_PX);
PreviewServer preview(frame, playback);

float angleDeg = 0.0f;
int testOffset = 0;
uint32_t lastFrameMs = 0;

void renderNextFrame(uint32_t elapsedMs) {
  if (MATRIX_TEST_PATTERN) {
    renderTestPattern(testOffset, frame);
    testOffset = (testOffset + 1) % kFrameSize;
    return;
  }

  const PlaybackSnapshot snap = playback.get();
  if (!snap.art) {
    renderIdle(frame);
    return;
  }
  // Negative angle = clockwise spin; holds its position while paused.
  if (snap.isPlaying) angleDeg = fmodf(angleDeg - kDegreesPerMs * elapsedMs + 360.0f, 360.0f);
  renderRecord(*snap.art, angleDeg, frame);
}

}  // namespace

void setup() {
  Serial.begin(kSerialBaud);
  const uint32_t serialStart = millis();
  while (!Serial && millis() - serialStart < kSerialWaitMs) delay(10);

  LOG("Spotify Matrix starting (PSRAM %u KB free)", (unsigned)(ESP.getFreePsram() / 1024));
  matrix.begin();
  renderIdle(frame);
  matrix.show(frame);

  if (MATRIX_TEST_PATTERN) {
    LOG("test pattern mode (MATRIX_TEST_PATTERN=1): Wi-Fi and Spotify skipped");
    return;
  }

  const bool online =
      connectWifi(WIFI_SSID, WIFI_PASSWORD, MATRIX_HOSTNAME, MATRIX_WIFI_CONNECT_TIMEOUT_S * 1000);
  if (online && MATRIX_PREVIEW_ENABLED) preview.begin();

  spotify.begin();
  if (spotify.configured()) {
    startSpotifyPoller(spotify, playback, MATRIX_POLL_SECONDS * 1000);
  } else {
    LOG("spotify: credentials missing in .env (client id/secret/refresh token), showing idle");
  }
}

void loop() {
  const uint32_t now = millis();
  if (now - lastFrameMs >= kFrameIntervalMs) {
    renderNextFrame(lastFrameMs ? now - lastFrameMs : 0);
    matrix.show(frame);
    lastFrameMs = now;
  }
  preview.handle();
  delay(1);
}
