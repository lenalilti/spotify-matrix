#pragma once

#include "playback_state.h"
#include "spotify_client.h"

// How often to ask Spotify what is playing. Spotify cannot push changes, so
// the board polls fast while music plays and slows down once it stops.
struct PollIntervals {
  uint32_t playingMs;     // music playing
  uint32_t idleMs;        // paused or stopped, for the first sleepAfterMs
  uint32_t sleepMs;       // nothing played for longer than sleepAfterMs
  uint32_t sleepAfterMs;
};

// Starts a background task that polls Spotify, downloads new album art when
// the track changes, and publishes the result and link health to state.
void startSpotifyPoller(SpotifyClient& client, PlaybackState& state, const PollIntervals& intervals);
