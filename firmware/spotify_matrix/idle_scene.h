#pragma once

#include <stdint.h>

#include "frame.h"

// Shown when nothing is playing: soft glowing blobs in a 70s palette that
// glide to new spots now and then and slowly cross-fade between colours.
void renderIdle(Frame& out, uint32_t nowMs);
