#include "bidi_text.h"

#include <algorithm>

#include "hebrew_font.h"

namespace {

// U+00C0..U+00FF without diacritics.
constexpr const char kLatin1Plain[] =
    "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPs"
    "aaaaaaaceeeeiiiidnooooo/ouuuuypy";

constexpr uint16_t kSkip = 0;  // marks, not glyphs

// Plain stand-in for common punctuation at U+2010..U+2026 (dashes, quotes).
uint16_t generalPunctuation(uint32_t cp) {
  if (cp >= 0x2010 && cp <= 0x2015) return '-';
  if (cp >= 0x2018 && cp <= 0x201B) return '\'';
  if (cp >= 0x201C && cp <= 0x201F) return '"';
  if (cp == 0x2026) return '.';
  return '?';
}

// Maps a code point to a glyph, kSkip, or '?'.
uint16_t toGlyph(uint32_t cp) {
  if (cp < 0x80) return cp;
  if (cp >= 0xC0 && cp <= 0xFF) return kLatin1Plain[cp - 0xC0];
  if (cp == 0xA0) return ' ';
  if (cp >= 0x05D0 && cp <= 0x05EA) return kHebrewFirst + (cp - 0x05D0);
  if (cp == 0x05BE) return '-';                       // maqaf
  if (cp == 0x05F3) return '\'';                      // geresh
  if (cp == 0x05F4) return '"';                       // gershayim
  if (cp >= 0x0591 && cp <= 0x05C7) return kSkip;     // vowel points, cantillation
  if (cp == 0x200E || cp == 0x200F) return kSkip;     // direction marks
  if (cp >= 0x2010 && cp <= 0x2026) return generalPunctuation(cp);
  return '?';
}

// Decodes one UTF-8 sequence and advances s; broken sequences give '?'.
uint32_t nextCodePoint(const char*& s) {
  const uint8_t c = *s++;
  if (c < 0x80) return c;
  const int extra = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : 0;
  if (!extra) return '?';
  uint32_t cp = c & (0x3F >> extra);
  for (int i = 0; i < extra; ++i, ++s) {
    if ((*s & 0xC0) != 0x80) return '?';
    cp = (cp << 6) | (*s & 0x3F);
  }
  return cp;
}

// kNumber: digits, which always read left to right but join a right-to-left
// context when one precedes them (UAX #9 European numbers).
enum class Dir : uint8_t { kLtr, kRtl, kNumber, kNeutral };

Dir direction(uint16_t g) {
  if (isHebrewGlyph(g)) return Dir::kRtl;
  if (g < 0x80 && isdigit(g)) return Dir::kNumber;
  if (g < 0x80 && isalpha(g)) return Dir::kLtr;
  return Dir::kNeutral;
}

uint16_t mirrored(uint16_t g) {
  switch (g) {
    case '(': return ')';
    case ')': return '(';
    case '[': return ']';
    case ']': return '[';
    case '{': return '}';
    case '}': return '{';
    case '<': return '>';
    case '>': return '<';
    default: return g;
  }
}

}  // namespace

DisplayLine toDisplayLine(const String& utf8, size_t maxGlyphs) {
  DisplayLine line;
  std::vector<uint16_t> logical;
  for (const char* s = utf8.c_str(); *s;) {
    const uint16_t g = toGlyph(nextCodePoint(s));
    if (g != kSkip) logical.push_back(g);
  }
  // Trim spaces, then cut long lines (in reading order, before reordering).
  while (!logical.empty() && logical.back() == ' ') logical.pop_back();
  logical.erase(logical.begin(),
                std::find_if(logical.begin(), logical.end(), [](uint16_t g) { return g != ' '; }));
  if (logical.size() > maxGlyphs) {
    logical.resize(maxGlyphs - 3);
    logical.insert(logical.end(), 3, '.');
  }
  const size_t n = logical.size();
  if (!n) return line;

  // Base direction from the first letter (UAX #9 rules P2-P3).
  std::vector<Dir> dirs(n);
  Dir base = Dir::kNeutral;
  for (size_t i = 0; i < n; ++i) {
    dirs[i] = direction(logical[i]);
    const bool letter = dirs[i] == Dir::kLtr || dirs[i] == Dir::kRtl;
    if (base == Dir::kNeutral && letter) base = dirs[i];
    if (dirs[i] == Dir::kRtl) line.hasHebrew = true;
  }
  if (base == Dir::kNeutral) base = Dir::kLtr;
  line.rtl = base == Dir::kRtl;

  // Numbers count as right-to-left for their neighbours when the last letter
  // before them is Hebrew, or there is none in a right-to-left line (W7, N1).
  std::vector<Dir> context(dirs);
  Dir lastLetter = base;
  for (size_t i = 0; i < n; ++i) {
    if (dirs[i] == Dir::kLtr || dirs[i] == Dir::kRtl) lastLetter = dirs[i];
    if (dirs[i] == Dir::kNumber) context[i] = lastLetter;
  }

  // Neutrals take the direction of matching strong neighbours, else the base (N1-N2).
  std::vector<uint8_t> levels(n);
  for (size_t i = 0; i < n; ++i) {
    Dir d = context[i];
    if (d == Dir::kNeutral) {
      Dir before = base, after = base;
      for (size_t j = i; j-- > 0;) if (context[j] != Dir::kNeutral) { before = context[j]; break; }
      for (size_t j = i + 1; j < n; ++j) if (context[j] != Dir::kNeutral) { after = context[j]; break; }
      d = before == after ? before : base;
    }
    // Embedding levels (I1-I2): right-to-left text is odd; left-to-right text
    // and numbers inside right-to-left text sit one level higher.
    if (dirs[i] == Dir::kNumber) levels[i] = (line.rtl || d == Dir::kRtl) ? 2 : 0;
    else levels[i] = line.rtl ? (d == Dir::kRtl ? 1 : 2) : (d == Dir::kRtl ? 1 : 0);
  }

  // Reverse runs from the highest level down to 1 (L2), mirroring brackets in RTL runs (L4).
  std::vector<size_t> order(n);
  for (size_t i = 0; i < n; ++i) order[i] = i;
  const uint8_t top = *std::max_element(levels.begin(), levels.end());
  for (uint8_t level = top; level >= 1; --level) {
    for (size_t i = 0; i < n;) {
      if (levels[order[i]] < level) { ++i; continue; }
      size_t j = i;
      while (j < n && levels[order[j]] >= level) ++j;
      std::reverse(order.begin() + i, order.begin() + j);
      i = j;
    }
  }
  line.glyphs.reserve(n);
  for (size_t i : order) {
    line.glyphs.push_back(levels[i] & 1 ? mirrored(logical[i]) : logical[i]);
  }
  return line;
}
