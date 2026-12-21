#pragma once

#include <Arduino.h>

#include <mutex>

#include "album_art.h"
#include "lyrics.h"

struct PlaybackSnapshot {
  ArtImagePtr art;  // nullptr = nothing to show
  bool isPlaying = false;
  String title;
  String artist;
  String listener;  // account playing it; empty with a single account
  LyricsPtr lyrics;           // synced lyrics, nullptr if none or not wanted
  uint32_t progressMs = 0;    // position when Spotify answered...
  uint32_t progressAtMs = 0;  // ...at this millis()

  // Current position, counted forward from the last poll while playing.
  uint32_t positionMs() const {
    return progressMs + (isPlaying ? millis() - progressAtMs : 0);
  }
};

// Health of the Spotify connection, shown on the preview page.
enum class SpotifyLink { kStarting, kNoWifi, kOk, kRateLimited, kError };

struct SpotifyHealth {
  SpotifyLink link = SpotifyLink::kStarting;
  String detail;             // last error message, if any
  uint32_t retryAtMs = 0;    // millis() when a rate limit ends
  uint32_t apiCalls = 0;     // currently-playing requests since boot
  uint32_t tokenCalls = 0;   // token refreshes since boot
};

inline const char* spotifyLinkName(SpotifyLink link) {
  switch (link) {
    case SpotifyLink::kStarting: return "starting";
    case SpotifyLink::kNoWifi: return "no_wifi";
    case SpotifyLink::kOk: return "ok";
    case SpotifyLink::kRateLimited: return "rate_limited";
    case SpotifyLink::kError: return "error";
  }
  return "unknown";
}

// Thread-safe hand-off between the Spotify poller task and the render loop.
class PlaybackState {
 public:
  PlaybackSnapshot get() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_;
  }

  void set(PlaybackSnapshot snapshot) {
    std::lock_guard<std::mutex> lock(mutex_);
    snapshot_ = std::move(snapshot);
  }

  SpotifyHealth health() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return health_;
  }

  void setHealth(SpotifyHealth health) {
    std::lock_guard<std::mutex> lock(mutex_);
    health_ = std::move(health);
  }

 private:
  mutable std::mutex mutex_;
  PlaybackSnapshot snapshot_;
  SpotifyHealth health_;
};
