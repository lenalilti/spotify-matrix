#pragma once

#include <Arduino.h>

#include <memory>

#include "psram_alloc.h"

// When one word of a line starts, and where it sits in the line's text.
struct LyricWord {
  uint32_t startMs;
  uint16_t charStart;  // byte offsets into the line's text
  uint16_t charEnd;
};

// One timed line. Its text and words live in Lyrics' shared PSRAM pools, so
// a song costs a few large PSRAM blocks instead of many small internal ones.
struct LyricLine {
  uint32_t startMs = 0;
  uint32_t endMs = 0;     // 0 = unknown
  uint32_t textAt = 0;    // offset into the text pool
  uint16_t textLen = 0;   // 0: an instrumental gap
  uint32_t wordAt = 0;    // first word in Lyrics::words
  uint16_t wordCount = 0; // 0 unless the source times each word
};

// Time-synced song lyrics, lines sorted by start time.
class Lyrics {
 public:
  PsramVector<LyricLine> lines;
  PsramVector<LyricWord> words;
  bool wordTimed = false;  // some lines carry per-word start times

  // Index of the line playing at positionMs, or -1 before the first line.
  int indexAt(uint32_t positionMs) const;
  String textOf(const LyricLine& line) const;
  const LyricWord* wordsOf(const LyricLine& line) const { return words.data() + line.wordAt; }

  // Limits on untrusted input: past them lines or words are dropped, which
  // also bounds memory use.
  static constexpr size_t kMaxLines = 1000;
  static constexpr size_t kMaxLineBytes = 512;
  static constexpr size_t kMaxTextBytes = 64 * 1024;
  static constexpr size_t kMaxWords = 8000;

  // Building: append a line, then its words (in order), then sort. Each
  // returns false when a limit is reached and nothing was added.
  bool addLine(uint32_t startMs, uint32_t endMs, const String& text);
  // Another time the last line is sung; shares its text.
  bool repeatLastLine(uint32_t startMs);
  bool addWord(const LyricWord& word);
  void dropWordsOfLastLine();
  void sortLines();

 private:
  PsramVector<char> text_;
};

using LyricsPtr = std::shared_ptr<const Lyrics>;

// Parses LRC text ("[mm:ss.xx]line"); lines with several time tags repeat.
// Returns nullptr when no timed line is found.
LyricsPtr parseLrc(const char* lrc);

// Parses LRCLIB's "lyricsfile" (a small YAML document with per-word start
// times). Returns nullptr when it holds no timed line.
LyricsPtr parseLyricsFile(const char* yaml);

// Looks the song up on an LRCLIB server (MATRIX_LYRICS_URL). Returns nullptr
// when the song has no synced lyrics or the request fails.
LyricsPtr fetchLyrics(const String& title, const String& artist, const String& album,
                      uint32_t durationMs);
