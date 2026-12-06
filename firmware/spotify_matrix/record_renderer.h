#pragma once

#include "album_art.h"
#include "frame.h"

// Album art cropped to a disk and rotated by angleDeg (counter-clockwise),
// with a dark rim, centre label and spindle hole. Same look as the Python
// render_record().
void renderRecord(const ArtImage& art, float angleDeg, Frame& out);

// Empty turntable outline shown when nothing is playing.
void renderIdle(Frame& out);

// Scrolling colour stripes for checking panel wiring and colour order.
void renderTestPattern(int offset, Frame& out);
