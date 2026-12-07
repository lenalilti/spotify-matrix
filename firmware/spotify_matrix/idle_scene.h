#pragma once

#include <stdint.h>

#include "frame.h"

// Animated screens for when nothing is playing. Each draws a full frame for
// the given time; they keep their own state between calls.

// Slow, trippy 70s-palette scenes (lava, plasma, spiral, rings, stripes)
// that cross-fade into each other.
void renderSeventies(Frame& out, uint32_t nowMs);

// Aquarium: water with shimmering light, swaying weed, sand, fish, bubbles.
void renderFishTank(Frame& out, uint32_t nowMs);

// One big soft orange glow that glides around and slowly shifts hue.
void renderOrangeBlob(Frame& out, uint32_t nowMs);

// Hanukkah menorah: the shamash plus `night` (1-8) candles, lit from the
// right, with flickering flames.
void renderHanukkiah(Frame& out, uint32_t nowMs, uint8_t night);
