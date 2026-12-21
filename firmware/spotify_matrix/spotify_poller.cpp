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
// Shortest sleep between loop passes, so a due-now schedule can't spin.
constexpr uint32_t kMinWaitMs = 100;

// One Spotify account and its own polling schedule.
struct Account {
  SpotifyClient* client;
  uint32_t nextPollMs;     // millis() when it is due
  uint32_t lastPlayingMs;  // last time it was playing, for the sleep interval
  int errorStreak = 0;     // failed polls in a row, for back-off
  bool hasItem = false;    // last good poll returned a track or episode
  NowPlaying now;
  SpotifyHealth health;
};

struct PollerContext {
  std::vector<Account> accounts;  // priority order
  PlaybackState* state;
  PollIntervals intervals;
  std::function<bool()> wantLyrics;
};

bool isDue(const Account& account) {
  return (int32_t)(millis() - account.nextPollMs) >= 0;
}

bool isPlaying(const Account& account) {
  return account.hasItem && account.now.isPlaying;
}

// Wait before the next poll when nothing is playing.
uint32_t idleWaitMs(const PollIntervals& intervals, uint32_t lastPlayingMs) {
  const bool asleep = millis() - lastPlayingMs >= intervals.sleepAfterMs;
  return asleep ? intervals.sleepMs : intervals.idleMs;
}

// TLS buffers fit in internal RAM for one session only, so close the others.
void closeConnectionsExcept(PollerContext& ctx, const SpotifyClient* keep) {
  for (Account& account : ctx.accounts) {
    if (account.client != keep) account.client->closeConnection();
  }
}

// Polls one account and schedules its next poll. Returns the poll result.
PollResult pollAccount(PollerContext& ctx, Account& account) {
  closeConnectionsExcept(ctx, account.client);
  const PollIntervals& intervals = ctx.intervals;
  NowPlaying now;
  const PollResult result = account.client->pollNowPlaying(now);
  account.errorStreak = result == PollResult::kError ? account.errorStreak + 1 : 0;

  uint32_t waitMs = intervals.playingMs;
  switch (result) {
    case PollResult::kPlaying:
      account.hasItem = true;
      account.now = now;
      account.health = {SpotifyLink::kOk};
      if (now.isPlaying) {
        account.lastPlayingMs = millis();
      } else {
        waitMs = idleWaitMs(intervals, account.lastPlayingMs);
      }
      break;
    case PollResult::kNothing:
      account.hasItem = false;
      account.health = {SpotifyLink::kOk};
      waitMs = idleWaitMs(intervals, account.lastPlayingMs);
      break;
    case PollResult::kRateLimited:
      waitMs = max(waitMs, account.client->retryAfterMs());
      account.health = {SpotifyLink::kRateLimited, "", millis() + waitMs};
      break;
    case PollResult::kError:
      // Double the wait per failure up to the sleep interval, so a lasting
      // fault (e.g. a revoked token) doesn't hammer Spotify.
      waitMs = min<uint32_t>(intervals.playingMs << min(account.errorStreak - 1, 8),
                             max(intervals.playingMs, intervals.sleepMs));
      account.health = {SpotifyLink::kError, account.client->lastError()};
      break;
  }
  account.nextPollMs = millis() + waitMs;
  return result;
}

// The account to show among the first `count`: the first one playing, else
// the first with a paused item, else none.
const Account* pickShown(const PollerContext& ctx, size_t count) {
  for (size_t i = 0; i < count; ++i) {
    if (isPlaying(ctx.accounts[i])) return &ctx.accounts[i];
  }
  for (size_t i = 0; i < count; ++i) {
    if (ctx.accounts[i].hasItem) return &ctx.accounts[i];
  }
  return nullptr;
}

int severity(SpotifyLink link) {
  switch (link) {
    case SpotifyLink::kError: return 3;
    case SpotifyLink::kRateLimited: return 2;
    case SpotifyLink::kStarting: return 1;
    default: return 0;
  }
}

// Publishes the worst link health among the first `count` accounts, with the
// request counts of all of them.
void publishHealth(const PollerContext& ctx, size_t count) {
  const bool named = ctx.accounts.size() > 1;
  SpotifyHealth health = ctx.accounts[0].health;
  const char* label = ctx.accounts[0].client->label();
  for (size_t i = 1; i < count; ++i) {
    if (severity(ctx.accounts[i].health.link) > severity(health.link)) {
      health = ctx.accounts[i].health;
      label = ctx.accounts[i].client->label();
    }
  }
  if (named && !health.detail.isEmpty()) health.detail = String(label) + ": " + health.detail;
  health.apiCalls = health.tokenCalls = 0;
  for (const Account& account : ctx.accounts) {
    health.apiCalls += account.client->apiCalls();
    health.tokenCalls += account.client->tokenCalls();
  }
  ctx.state->setHealth(std::move(health));
}

void publishNoWifi(const PollerContext& ctx) {
  ctx.state->setHealth({SpotifyLink::kNoWifi});
}

void logStatusChange(const String& status) {
  static String last;
  if (status != last) {
    LOG("spotify: %s", status.c_str());
    last = status;
  }
}

// Wait until the earliest of the first `count` accounts is due.
uint32_t nextWaitMs(const PollerContext& ctx, size_t count) {
  int32_t waitMs = INT32_MAX;
  for (size_t i = 0; i < count; ++i) {
    waitMs = min(waitMs, (int32_t)(ctx.accounts[i].nextPollMs - millis()));
  }
  return max<int32_t>(waitMs, kMinWaitMs);
}

void pollerTask(void* arg) {
  PollerContext& ctx = *static_cast<PollerContext*>(arg);  // lives as long as the task
  const bool named = ctx.accounts.size() > 1;

  String currentKey, currentUrl;
  ArtImagePtr currentArt;
  String lyricsKey;  // song the lyrics below were looked up for
  LyricsPtr currentLyrics;
  int consecutiveFailures = 0;  // reset by a good poll or a Wi-Fi reconnect

  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      logStatusChange("waiting for Wi-Fi");
      publishNoWifi(ctx);
      vTaskDelay(pdMS_TO_TICKS(ctx.intervals.playingMs));
      continue;
    }

    // Poll in priority order; accounts after one that is playing are skipped.
    size_t reachable = ctx.accounts.size();
    for (size_t i = 0; i < ctx.accounts.size(); ++i) {
      Account& account = ctx.accounts[i];
      if (isDue(account)) {
        const bool failed = pollAccount(ctx, account) == PollResult::kError;
        consecutiveFailures = failed ? consecutiveFailures + 1 : 0;
      }
      if (isPlaying(account)) {
        reachable = i + 1;
        break;
      }
    }

    const Account* shown = pickShown(ctx, reachable);
    if (shown) {
      const NowPlaying& now = shown->now;
      if (now.key != currentKey || now.imageUrl != currentUrl) {
        closeConnectionsExcept(ctx, nullptr);
        ArtImagePtr art = loadAlbumArt(now.imageUrl, MATRIX_ART_MIN_SOURCE_PX);
        if (art) {
          currentArt = art;
          currentKey = now.key;
          currentUrl = now.imageUrl;
        }
      }
      if (now.key != lyricsKey) currentLyrics = nullptr;
      // Looked up once per song, also when it has none, so misses aren't retried.
      if (now.isTrack && now.key != lyricsKey && ctx.wantLyrics()) {
        closeConnectionsExcept(ctx, nullptr);
        currentLyrics = fetchLyrics(now.title, now.artist, now.album, now.durationMs);
        lyricsKey = now.key;
      }
      const String listener = named ? shown->client->label() : "";
      ctx.state->set({currentArt, now.isPlaying, now.title, now.artist, listener,
                      ctx.wantLyrics() ? currentLyrics : nullptr, now.progressMs,
                      now.receivedAtMs});
      const String prefix = named ? String("[") + listener + "] " : String();
      logStatusChange(prefix + (now.isPlaying ? "playing " : "paused ") + now.artist + " - " +
                      now.title);
    } else {
      currentKey = currentUrl = lyricsKey = "";
      currentArt = nullptr;
      currentLyrics = nullptr;
      ctx.state->set({});
      logStatusChange("no currently playing item");
    }
    publishHealth(ctx, reachable);

    if (consecutiveFailures >= kFailuresBeforeReconnect) {
      // Link can look connected while traffic stalls; a reconnect clears it.
      LOG("wifi: %d failed polls in a row, reconnecting (RSSI %d dBm, heap %u)",
          consecutiveFailures, WiFi.RSSI(), (unsigned)ESP.getFreeHeap());
      closeConnectionsExcept(ctx, nullptr);
      WiFi.reconnect();
      consecutiveFailures = 0;
    }
    vTaskDelay(pdMS_TO_TICKS(nextWaitMs(ctx, reachable)));
  }
}

}  // namespace

void startSpotifyPoller(std::vector<SpotifyClient*> accounts, PlaybackState& state,
                        const PollIntervals& intervals, std::function<bool()> wantLyrics) {
  if (accounts.empty()) return;
  auto* ctx = new PollerContext{{}, &state, intervals, std::move(wantLyrics)};
  const uint32_t nowMs = millis();  // boot counts as recent activity
  for (SpotifyClient* client : accounts) {
    LOG("spotify: polling account \"%s\"", client->label());
    ctx->accounts.push_back({client, nowMs, nowMs});
  }
  xTaskCreatePinnedToCore(pollerTask, "spotify_poll", kTaskStackBytes, ctx, kTaskPriority,
                          nullptr, kTaskCore);
}
