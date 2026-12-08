#pragma once

#include "album_art.h"
#include "config.h"
#include "frame.h"
#include "text_layer.h"

// Where the track name goes, if anywhere.
enum class TextPlacement : uint8_t {
  kOff = 0,
  kStripBelow = 1,   // disc shrinks to the top, name in a strip at the bottom
  kAroundDisc = 2,   // disc shrinks to the centre, name curves around it
  kBandOverDisc = 3,  // full-size disc, name in a dark band across it
  kPopup = 4          // rounded box in the middle, title over artist
};

struct RecordStyle {
  bool rim = true;  // dark outer lip of the record
  TextPlacement text = TextPlacement::kOff;

  bool operator==(const RecordStyle& o) const { return rim == o.rim && text == o.text; }
};

// Album art cropped to a disk and rotated by angleDeg (counter-clockwise),
// with optional rim, a centre label and spindle hole, plus text laid out per
// style. Straight layouts stack the lines; each scrolls on its own when too
// long. Around the disc only the first line is drawn, turning by ringAngleDeg.
struct RecordText {
  static constexpr int kMaxLines = MATRIX_TEXT_MAX_LINES;
  const TextLayer* lines[kMaxLines] = {};
  float scrollPx[kMaxLines] = {};
  int count = 0;
  bool dimAfterFirst = false;  // later lines dimmer (artist under the title)
  float opacity = 1;           // 0-1, fades the text and its backdrop
  float slidePx = 0;           // box only: pixels below its resting place
  float ringAngleDeg = 0;      // around the disc: clockwise turn of the text
  // Straight layouts: offset from the frame centre (+x right, +y up), or
  // bouncing around the screen driftPx along its path when drift is set.
  int offsetX = 0, offsetY = 0;
  bool drift = false;
  float driftPx = 0;

  void add(const TextLayer& line, float scroll) {
    if (count < kMaxLines) {
      lines[count] = &line;
      scrollPx[count++] = scroll;
    }
  }
};

// art may be null: then an empty record (grey lip and centre dot on black).
void renderRecord(const ArtImage* art, float angleDeg, const RecordStyle& style,
                  const RecordText& text, Frame& out);

// Draws only the text, per style, over whatever out already holds (used on
// idle screens). Layouts tied to the disc fall back to the band.
void renderTextOverlay(const RecordStyle& style, const RecordText& text, Frame& out);

// Static colour bars and grey ramp for checking wiring, colour order and timing.
void renderTestPattern(Frame& out);
