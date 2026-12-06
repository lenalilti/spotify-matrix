#include "spotify_poller.h"

#include <WiFi.h>

#include "config.h"
#include "log.h"

namespace {

// TLS handshakes need a deep stack; network work runs on core 0 so the
// render loop (core 1) keeps a steady frame rate.
constexpr uint32_t kTaskStackBytes = 16 * 1024;
constexpr UBaseType_t kTaskPriority = 1;
constexpr BaseType_t kTaskCore = 0;

struct PollerContext {
  SpotifyClient* client;
  PlaybackState* state;
  uint32_t pollMs;
};

void logStatusChange(const String& status) {
  static String last;
  if (status != last) {
    LOG("spotify: %s", status.c_str());
    last = status;
  }
}

void pollerTask(void* arg) {
  const PollerContext ctx = *static_cast<PollerContext*>(arg);
  delete static_cast<PollerContext*>(arg);

  String currentKey, currentUrl;
  ArtImagePtr currentArt;

  for (;;) {
    uint32_t waitMs = ctx.pollMs;

    if (WiFi.status() != WL_CONNECTED) {
      logStatusChange("waiting for Wi-Fi");
    } else {
      NowPlaying now;
      switch (ctx.client->pollNowPlaying(now)) {
        case PollResult::kPlaying: {
          if (now.key != currentKey || now.imageUrl != currentUrl) {
            ctx.client->closeConnection();
            ArtImagePtr art = loadAlbumArt(now.imageUrl, MATRIX_ART_MIN_SOURCE_PX);
            if (art) {
              currentArt = art;
              currentKey = now.key;
              currentUrl = now.imageUrl;
            }
          }
          ctx.state->set({currentArt, now.isPlaying, now.title, now.artist});
          logStatusChange(String(now.isPlaying ? "playing " : "paused ") + now.artist + " - " +
                          now.title);
          break;
        }
        case PollResult::kNothing:
          currentKey = currentUrl = "";
          currentArt = nullptr;
          ctx.state->set({});
          logStatusChange("no currently playing item");
          break;
        case PollResult::kRateLimited:
          waitMs = max(waitMs, ctx.client->retryAfterMs());
          logStatusChange("rate limited, backing off");
          break;
        case PollResult::kError:
          logStatusChange("poll failed (see log above)");
          break;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(waitMs));
  }
}

}  // namespace

void startSpotifyPoller(SpotifyClient& client, PlaybackState& state, uint32_t pollMs) {
  auto* ctx = new PollerContext{&client, &state, pollMs};
  xTaskCreatePinnedToCore(pollerTask, "spotify_poll", kTaskStackBytes, ctx, kTaskPriority,
                          nullptr, kTaskCore);
}
