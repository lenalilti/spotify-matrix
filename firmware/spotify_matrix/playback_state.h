#pragma once

#include <Arduino.h>

#include <mutex>

#include "album_art.h"

struct PlaybackSnapshot {
  ArtImagePtr art;  // nullptr = nothing to show
  bool isPlaying = false;
  String title;
  String artist;
};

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

 private:
  mutable std::mutex mutex_;
  PlaybackSnapshot snapshot_;
};
