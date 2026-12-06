#pragma once

#include "album_art.h"
#include "frame.h"
#include "text_layer.h"

// Where the track name goes, if anywhere.
enum class TextPlacement : uint8_t {
  kOff = 0,
  kStripBelow = 1,   // disc shrinks to the top, name in a strip at the bottom
  kAroundDisc = 2,   // disc shrinks to the centre, name curves around it
  kBandOverDisc = 3,  // full-size disc, name in a dark band across it
  kPopup = 4          // rounded box in the middle, title over artist, shown briefly
};

struct RecordStyle {
  bool rim = true;  // dark outer lip of the record
  TextPlacement text = TextPlacement::kOff;

  bool operator==(const RecordStyle& o) const { return rim == o.rim && text == o.text; }
};

// Album art cropped to a disk and rotated by angleDeg (counter-clockwise),
// with optional rim, a centre label and spindle hole, plus the track name
// laid out per style. Each line's scrollPx moves it when too long to fit.
struct RecordText {
  const TextLayer* line = nullptr;     // the name, or the title in pop-up mode
  const TextLayer* subLine = nullptr;  // artist under the title, pop-up mode only
  float scrollPx = 0;
  float subScrollPx = 0;
  float opacity = 1;  // 0-1, fades the text and its backdrop
  float slidePx = 0;  // pop-up only: pixels below its resting place
};

// art may be null: then an empty record (grey lip and centre dot on black).
void renderRecord(const ArtImage* art, float angleDeg, const RecordStyle& style,
                  const RecordText& text, Frame& out);

// Draws only the text, per style, over whatever out already holds (used on
// idle screens). Layouts tied to the disc fall back to the band.
void renderTextOverlay(const RecordStyle& style, const RecordText& text, Frame& out);

// Static colour bars and grey ramp for checking wiring, colour order and timing.
void renderTestPattern(Frame& out);
