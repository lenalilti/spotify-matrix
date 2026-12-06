#pragma once

#include "playback_state.h"
#include "spotify_client.h"

// Starts a background task that polls Spotify every pollMs, downloads new
// album art when the track changes, and publishes the result to state.
void startSpotifyPoller(SpotifyClient& client, PlaybackState& state, uint32_t pollMs);
