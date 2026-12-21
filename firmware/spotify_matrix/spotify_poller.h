#pragma once

#include <functional>
#include <vector>

#include "playback_state.h"
#include "spotify_client.h"

// How often to ask Spotify what is playing. Spotify cannot push changes, so
// the board polls fast while music plays and slows down once it stops.
// Each account follows these on its own schedule.
struct PollIntervals {
  uint32_t playingMs;     // music playing
  uint32_t idleMs;        // paused or stopped, for the first sleepAfterMs
  uint32_t sleepMs;       // nothing played for longer than sleepAfterMs
  uint32_t sleepAfterMs;
};

// Starts a background task that polls Spotify, downloads new album art when
// the track changes, and publishes the result and link health to state.
// Accounts are in priority order: while one is playing, the ones after it are
// not polled and the first account playing is shown. With nothing playing,
// the first paused item is shown. Synced lyrics are looked up for each new
// song while wantLyrics() returns true.
void startSpotifyPoller(std::vector<SpotifyClient*> accounts, PlaybackState& state,
                        const PollIntervals& intervals, std::function<bool()> wantLyrics);
