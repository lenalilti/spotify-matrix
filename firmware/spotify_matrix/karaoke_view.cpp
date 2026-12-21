#include "karaoke_view.h"

#include "config.h"

namespace {

constexpr int kMarginPx = 1;    // left and right
constexpr int kRowGapPx = 1;    // between rows of one lyric line
constexpr int kLineGapPx = 3;   // between lyric lines
constexpr int kFadeRows = 6;    // rows at the top and bottom edges that fade out
constexpr float kGlideMs = 180; // time constant of the glide to the next line
// Seeks and song starts jump instead of gliding past many lines.
constexpr float kSnapPx = kFrameSize * 1.5f;
// The sung line's top sits this far down the screen.
constexpr float kAnchorFlat = 0.3f;
constexpr float kAnchorTilted = 0.55f;
// Tilted: scale at the top row (1 at the anchor, growing below it).
constexpr float kTiltTopScale = 0.4f;
// Without word timing a line lights up over its characters times
// MATRIX_KARAOKE_MS_PER_CHAR, at least this long, unless the next line comes first.
constexpr uint32_t kMinSweepMs = 600;
// With word timing a word fills until the next word starts, but takes at most
// this many times its characters' worth, so a pause doesn't stretch it.
constexpr uint32_t kWordStretch = 3;
constexpr uint32_t kMinWordMs = 150;

constexpr Rgb kUnlitColor{235, 235, 235};
constexpr Rgb kUpcomingColor{140, 140, 140};
constexpr Rgb kPastColor{70, 70, 70};

// Where screen row y looks in the virtual column, relative to the anchor,
// and how much it is magnified there.
struct RowMap {
  float offset[kFrameSize];
  float scale[kFrameSize];
};

RowMap buildRowMap(bool tilted) {
  RowMap map;
  const float anchor = kFrameSize * (tilted ? kAnchorTilted : kAnchorFlat);
  // Scale grows linearly down the screen; the virtual distance to a row is
  // the integral of 1/scale, which is ln(scale)/slope.
  const float slope = (1.0f - kTiltTopScale) / anchor;
  for (int y = 0; y < kFrameSize; ++y) {
    if (tilted) {
      map.scale[y] = 1.0f + (y - anchor) * slope;
      map.offset[y] = logf(map.scale[y]) / slope;
    } else {
      map.scale[y] = 1.0f;
      map.offset[y] = y - (int)anchor;
    }
  }
  return map;
}

const RowMap& rowMap(bool tilted) {
  static const RowMap flat = buildRowMap(false);
  static const RowMap tilt = buildRowMap(true);
  return tilted ? tilt : flat;
}

// Bilinear coverage (0-255) at fractional bitmap coordinates.
float sample(const TextLayer& text, float u, float v) {
  u -= 0.5f;
  v -= 0.5f;
  const int u0 = (int)floorf(u), v0 = (int)floorf(v);
  const float fu = u - u0, fv = v - v0;
  return text.alpha(u0, v0) * (1 - fu) * (1 - fv) + text.alpha(u0 + 1, v0) * fu * (1 - fv) +
         text.alpha(u0, v0 + 1) * (1 - fu) * fv + text.alpha(u0 + 1, v0 + 1) * fu * fv;
}

// Fully saturated colour for a hue in [0, 1).
Rgb hueColor(float hue) {
  const float h = hue * 6.0f;
  const int sector = (int)h % 6;
  const uint8_t rise = (uint8_t)(255 * (h - floorf(h)));
  const uint8_t fall = 255 - rise;
  switch (sector) {
    case 0: return {255, rise, 0};
    case 1: return {fall, 255, 0};
    case 2: return {0, 255, rise};
    case 3: return {0, fall, 255};
    case 4: return {rise, 0, 255};
    default: return {255, 0, fall};
  }
}

// 32-bit integer hash (lowbias32), for repeatable "random" picks.
uint32_t hash32(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352d;
  x ^= x >> 15;
  x *= 0x846ca68b;
  x ^= x >> 16;
  return x;
}

Rgb mix(Rgb a, Rgb b, float t) {
  return {(uint8_t)(a.r + (b.r - a.r) * t), (uint8_t)(a.g + (b.g - a.g) * t),
          (uint8_t)(a.b + (b.b - a.b) * t)};
}

}  // namespace

// Greedy word wrap. Rows are slices of the original text, so byte offsets
// into it (word timings) map straight onto rows.
void KaraokeView::wrap(const String& text, uint8_t font, uint8_t capPx) {
  constexpr int kMaxWidth = kFrameSize - 2 * kMarginPx;
  int rowStart = -1, rowEnd = -1;  // current row's slice
  int start = 0;
  while (start <= (int)text.length()) {
    int end = text.indexOf(' ', start);
    if (end < 0) end = text.length();
    const int wordStart = start;
    start = end + 1;
    if (end == wordStart) continue;  // repeated space
    if (rowStart < 0) {
      rowStart = wordStart;
      rowEnd = end;
      continue;
    }
    probe_.setText(text.substring(rowStart, end), font, capPx);
    // A word wider than the panel gets a row of its own and is clipped.
    if (probe_.width() <= kMaxWidth) {
      rowEnd = end;
    } else {
      rows_.push_back({(uint16_t)rowStart, (uint16_t)rowEnd});
      rowStart = wordStart;
      rowEnd = end;
    }
  }
  if (rowStart >= 0) rows_.push_back({(uint16_t)rowStart, (uint16_t)rowEnd});
}

float KaraokeView::litWidthAt(const LaidLine& line, const String& text, int charPos, uint8_t font,
                              uint8_t capPx) {
  float before = 0;
  for (int r = 0; r < line.rowCount; ++r) {
    const Row& row = rows_[line.rowAt + r];
    if (charPos <= row.charEnd || r + 1 == line.rowCount) {
      const int upTo = constrain(charPos, (int)row.charStart, (int)row.charEnd);
      probe_.setText(text.substring(row.charStart, upTo), font, capPx);
      return before + probe_.width();
    }
    probe_.setText(text.substring(row.charStart, row.charEnd), font, capPx);
    before += probe_.width();
  }
  return before;
}

void KaraokeView::layOut(const Lyrics& lyrics, uint8_t font, uint8_t capPx) {
  rendered_.clear();
  laid_.clear();
  rows_.clear();
  laid_.reserve(lyrics.lines.size());
  wordStartPx_.assign(lyrics.words.size(), 0.0f);
  wordEndPx_.assign(lyrics.words.size(), 0.0f);
  probe_.setText("Ag", font, capPx);
  rowHeight_ = probe_.height();
  int top = 0;
  for (const LyricLine& line : lyrics.lines) {
    const String text = lyrics.textOf(line);
    LaidLine laid;
    laid.rowAt = rows_.size();
    wrap(text, font, capPx);
    laid.rowCount = rows_.size() - laid.rowAt;
    const LyricWord* words = lyrics.wordsOf(line);
    for (int w = 0; w < line.wordCount; ++w) {
      wordStartPx_[line.wordAt + w] = litWidthAt(laid, text, words[w].charStart, font, capPx);
      wordEndPx_[line.wordAt + w] = litWidthAt(laid, text, words[w].charEnd, font, capPx);
    }
    const int rows = max<int>(laid.rowCount, 1);  // an empty line leaves a gap
    laid.top = top;
    laid.height = rows * rowHeight_ + (rows - 1) * kRowGapPx;
    top += laid.height + kLineGapPx;
    laid_.push_back(laid);
  }
}

std::vector<TextLayer>& KaraokeView::rowsOf(int line) {
  auto found = rendered_.find(line);
  if (found != rendered_.end()) return found->second;
  std::vector<TextLayer>& rows = rendered_[line];
  const LaidLine& laid = laid_[line];
  const String text = lyrics_->textOf(lyrics_->lines[line]);
  rows.resize(laid.rowCount);
  for (int r = 0; r < laid.rowCount; ++r) {
    const Row& row = rows_[laid.rowAt + r];
    rows[r].setText(text.substring(row.charStart, row.charEnd), font_, capPx_);
  }
  return rows;
}

void KaraokeView::dropFarRows(int first, int last) {
  for (auto it = rendered_.begin(); it != rendered_.end();) {
    it = it->first < first || it->first > last ? rendered_.erase(it) : std::next(it);
  }
}

float KaraokeView::sungPx(int index, int32_t positionMs, float totalPx) const {
  const PsramVector<LyricLine>& lines = lyrics_->lines;
  const LyricLine& line = lines[index];
  // Nothing may stay unlit once the next line starts.
  const uint32_t nextLineMs = index + 1 < (int)lines.size() ? lines[index + 1].startMs : UINT32_MAX;

  if (line.wordCount > 0) {
    const LyricWord* words = lyrics_->wordsOf(line);
    const int count = line.wordCount;
    int k = -1;
    while (k + 1 < count && (int32_t)words[k + 1].startMs <= positionMs) ++k;
    if (k < 0) return 0;
    const LyricWord& word = words[k];
    uint32_t endMs = k + 1 < count ? words[k + 1].startMs
                     : line.endMs > word.startMs ? line.endMs
                                                 : nextLineMs;
    const uint32_t chars = word.charEnd - word.charStart;
    const uint32_t longest = max<uint32_t>(chars * MATRIX_KARAOKE_MS_PER_CHAR * kWordStretch, kMinWordMs);
    endMs = min(endMs, word.startMs + longest);
    const float t = endMs > word.startMs
                        ? constrain((positionMs - (int32_t)word.startMs) / (float)(endMs - word.startMs), 0.0f, 1.0f)
                        : 1.0f;
    const float startPx = wordStartPx_[line.wordAt + k];
    return startPx + t * (wordEndPx_[line.wordAt + k] - startPx);
  }

  uint32_t sweepMs = max<uint32_t>(line.textLen * MATRIX_KARAOKE_MS_PER_CHAR, kMinSweepMs);
  sweepMs = min(sweepMs, nextLineMs - line.startMs);
  if (sweepMs == 0) return totalPx;
  return totalPx * constrain((positionMs - (int32_t)line.startMs) / (float)sweepMs, 0.0f, 1.0f);
}

// Same line, same colour, so it holds steady while lit; differs per song too.
Rgb KaraokeView::randomColor(int index) const {
  const uint32_t songSeed = lyrics_->lines.back().startMs;
  return hueColor((hash32(songSeed ^ (uint32_t)index * 0x9E3779B9u) & 0xFFFF) / 65536.0f);
}

void KaraokeView::render(const LyricsPtr& lyrics, int32_t positionMs, float elapsedMs,
                         const Style& style, Frame& out) {
  const uint8_t font = style.font, capPx = style.capPx;
  const bool tilted = style.tilted;
  out.fill({0, 0, 0});
  if (!lyrics || lyrics->lines.empty()) return;
  if (lyrics != lyrics_ || font != font_ || capPx != capPx_) {
    lyrics_ = lyrics;
    font_ = font;
    capPx_ = capPx;
    layOut(*lyrics, font, capPx);
    scrollSet_ = false;
  }

  const int index = lyrics->indexAt(max<int32_t>(positionMs, 0));
  // Before the first line, it waits a little below the anchor.
  const float target = index >= 0 ? laid_[index].top : -(float)(2 * rowHeight_);
  if (!scrollSet_ || fabsf(target - scrollY_) > kSnapPx) {
    scrollY_ = target;
    scrollSet_ = true;
  } else {
    scrollY_ += (target - scrollY_) * (1.0f - expf(-elapsedMs / kGlideMs));
  }

  const RowMap& map = rowMap(tilted);
  // Whole pixels keep flat text crisp; the tilted plane is resampled anyway.
  const float scroll = tilted ? scrollY_ : roundf(scrollY_);
  const float firstV = scroll + map.offset[0];
  const float lastV = scroll + map.offset[kFrameSize - 1];

  // Lines on screen, found once per frame.
  int first = -1, last = -2;
  for (int i = 0; i < (int)laid_.size(); ++i) {
    if (laid_[i].top + laid_[i].height < firstV) continue;
    if (laid_[i].top > lastV) break;
    if (first < 0) first = i;
    last = i;
  }
  dropFarRows(first - 1, last + 1);
  if (first < 0) return;

  // Pixels of the sung line already lit, counted across its rows.
  float litPx = 0;
  if (index >= first && index <= last) {
    float totalPx = 0;
    for (const TextLayer& row : rowsOf(index)) totalPx += row.width();
    litPx = sungPx(index, positionMs, totalPx);
  }

  const Rgb lit = index < 0 ? style.litColor
                  : style.randomColor ? randomColor(index) : style.litColor;
  const float centre = kFrameSize / 2.0f;
  const int pitch = rowHeight_ + kRowGapPx;
  for (int y = 0; y < kFrameSize; ++y) {
    const float v = scroll + map.offset[y];
    const float scale = map.scale[y];
    // Fade at the edges, and with distance on the tilted plane.
    float fade = min(1.0f, min(y + 1, kFrameSize - y) / (float)kFadeRows);
    if (tilted) fade *= constrain(scale, 0.3f, 1.0f);

    for (int i = first; i <= last; ++i) {
      const LaidLine& line = laid_[i];
      const float inLine = v - line.top;
      if (inLine < 0 || inLine >= line.height) continue;
      const int r = (int)(inLine / pitch);
      std::vector<TextLayer>& rows = rowsOf(i);
      if (r >= (int)rows.size()) break;
      const TextLayer& row = rows[r];
      const float rowV = inLine - r * pitch;
      const float left = (kFrameSize - row.width()) / 2.0f;

      // Lit width within this row: what is left after the rows before it.
      float rowLit = 0;
      if (i == index) {
        float before = 0;
        for (int k = 0; k < r; ++k) before += rows[k].width();
        rowLit = constrain(litPx - before, 0.0f, (float)row.width());
      }
      const Rgb base = i < index ? kPastColor : i > index ? kUpcomingColor : kUnlitColor;

      for (int x = 0; x < kFrameSize; ++x) {
        const float u = tilted ? centre + (x + 0.5f - centre) / scale - left : x + 0.5f - left;
        const float a = tilted ? sample(row, u, rowV) : row.alpha((int)floorf(u), (int)rowV);
        if (a < 1) continue;
        Rgb color = base;
        if (i == index) {
          // Lights up in reading order: from the left, or the right for Hebrew.
          const float along = row.rtl() ? row.width() - u : u;
          color = mix(kUnlitColor, lit, constrain(rowLit - along + 0.5f, 0.0f, 1.0f));
        }
        out.blend(x, y, color, (uint8_t)(a * fade));
      }
      break;
    }
  }
}
