#pragma once

#include <Arduino.h>

#include <map>
#include <vector>

#include "frame.h"
#include "lyrics.h"
#include "psram_alloc.h"
#include "text_layer.h"

// Full-screen karaoke: lyrics word-wrapped to the panel width and stacked
// like a teleprompter. The line being sung sits on a fixed row and lights up
// left to right; the next lines wait below and past ones fade out above.
// When the line changes the stack glides up. Tilted puts the stack on a
// receding plane: upcoming lines large at the bottom, past ones shrinking away.
class KaraokeView {
 public:
  struct Style {
    uint8_t font = 0;
    uint8_t capPx = 5;
    bool tilted = false;
    Rgb litColor{64, 208, 255};  // colour sung words light up in
    bool randomColor = false;    // instead, a bright colour picked per line
  };

  void render(const LyricsPtr& lyrics, int32_t positionMs, float elapsedMs, const Style& style,
              Frame& out);

 private:
  // One lyric line wrapped into rows, placed in a tall virtual column.
  // A slice of a lyric line's text that fits one screen row.
  struct Row {
    uint16_t charStart;
    uint16_t charEnd;
  };
  struct LaidLine {
    uint32_t rowAt = 0;     // first row in rows_
    uint16_t rowCount = 0;
    int top = 0;     // virtual-column y of its first row
    int height = 0;  // all rows plus the gaps between them
  };

  void layOut(const Lyrics& lyrics, uint8_t font, uint8_t capPx);
  // Appends the line's rows to rows_ (greedy word wrap).
  void wrap(const String& text, uint8_t font, uint8_t capPx);
  // Lit width (summed over rows) up to byte offset charPos of the line's text.
  float litWidthAt(const LaidLine& line, const String& text, int charPos, uint8_t font,
                   uint8_t capPx);
  // Rendered rows of a line, kept only while the line is near the screen.
  std::vector<TextLayer>& rowsOf(int line);
  void dropFarRows(int first, int last);
  // Lit width of the sung line at positionMs, out of totalPx.
  float sungPx(int index, int32_t positionMs, float totalPx) const;
  Rgb randomColor(int index) const;

  LyricsPtr lyrics_;  // what laid_ was built for
  uint8_t font_ = 255;
  uint8_t capPx_ = 0;
  int rowHeight_ = 0;
  // Layout lives in PSRAM: internal RAM is kept for TLS and Wi-Fi.
  PsramVector<LaidLine> laid_;
  PsramVector<Row> rows_;
  // Per word of Lyrics::words: lit width where it starts and ends.
  PsramVector<float> wordStartPx_, wordEndPx_;
  std::map<int, std::vector<TextLayer>> rendered_;
  TextLayer probe_;      // measures candidate rows while wrapping
  float scrollY_ = 0;    // virtual-column y now at the anchor row
  bool scrollSet_ = false;
};
