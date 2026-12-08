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
// Consecutive failed polls before forcing a Wi-Fi reconnect.
constexpr int kFailuresBeforeReconnect = 5;

struct PollerContext {
  SpotifyClient* client;
  PlaybackState* state;
  PollIntervals intervals;
};

// Wait before the next poll when nothing is playing.
uint32_t idleWaitMs(const PollIntervals& intervals, uint32_t lastPlayingMs) {
  const bool asleep = millis() - lastPlayingMs >= intervals.sleepAfterMs;
  return asleep ? intervals.sleepMs : intervals.idleMs;
}

// Publishes link health along with the client's request counts.
void publishHealth(const PollerContext& ctx, SpotifyHealth health) {
  health.apiCalls = ctx.client->apiCalls();
  health.tokenCalls = ctx.client->tokenCalls();
  ctx.state->setHealth(std::move(health));
}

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
  int consecutiveFailures = 0;  // reset by a Wi-Fi reconnect
  int errorStreak = 0;          // failed polls in a row, for back-off
  uint32_t lastPlayingMs = millis();  // boot counts as recent activity

  for (;;) {
    uint32_t waitMs = ctx.intervals.playingMs;

    if (WiFi.status() != WL_CONNECTED) {
      logStatusChange("waiting for Wi-Fi");
      publishHealth(ctx, {SpotifyLink::kNoWifi});
    } else {
      NowPlaying now;
      const PollResult result = ctx.client->pollNowPlaying(now);
      consecutiveFailures = result == PollResult::kError ? consecutiveFailures + 1 : 0;
      errorStreak = result == PollResult::kError ? errorStreak + 1 : 0;
      switch (result) {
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
          publishHealth(ctx, {SpotifyLink::kOk});
          if (now.isPlaying) {
            lastPlayingMs = millis();
          } else {
            waitMs = idleWaitMs(ctx.intervals, lastPlayingMs);
          }
          logStatusChange(String(now.isPlaying ? "playing " : "paused ") + now.artist + " - " +
                          now.title);
          break;
        }
        case PollResult::kNothing:
          currentKey = currentUrl = "";
          currentArt = nullptr;
          ctx.state->set({});
          publishHealth(ctx, {SpotifyLink::kOk});
          waitMs = idleWaitMs(ctx.intervals, lastPlayingMs);
          logStatusChange("no currently playing item");
          break;
        case PollResult::kRateLimited:
          waitMs = max(waitMs, ctx.client->retryAfterMs());
          publishHealth(ctx, {SpotifyLink::kRateLimited, "", millis() + waitMs});
          logStatusChange("rate limited, backing off");
          break;
        case PollResult::kError:
          // Double the wait per failure up to the sleep interval, so a lasting
          // fault (e.g. a revoked token) doesn't hammer Spotify.
          waitMs = min<uint32_t>(ctx.intervals.playingMs << min(errorStreak - 1, 8),
                                 max(ctx.intervals.playingMs, ctx.intervals.sleepMs));
          publishHealth(ctx, {SpotifyLink::kError, ctx.client->lastError()});
          logStatusChange("poll failed (see log above)");
          if (consecutiveFailures >= kFailuresBeforeReconnect) {
            // Link can look connected while traffic stalls; a reconnect clears it.
            LOG("wifi: %d failed polls in a row, reconnecting (RSSI %d dBm, heap %u)",
                consecutiveFailures, WiFi.RSSI(), (unsigned)ESP.getFreeHeap());
            ctx.client->closeConnection();
            WiFi.reconnect();
            consecutiveFailures = 0;
          }
          break;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(waitMs));
  }
}

}  // namespace

void startSpotifyPoller(SpotifyClient& client, PlaybackState& state, const PollIntervals& intervals) {
  auto* ctx = new PollerContext{&client, &state, intervals};
  xTaskCreatePinnedToCore(pollerTask, "spotify_poll", kTaskStackBytes, ctx, kTaskPriority,
                          nullptr, kTaskCore);
}
