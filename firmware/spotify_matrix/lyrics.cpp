#include "lyrics.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>

#include <algorithm>

#include "config.h"
#include "log.h"

namespace {

constexpr uint32_t kHttpTimeoutMs = 15000;
// LRCLIB asks clients to name themselves.
constexpr const char* kUserAgent = "spotify-matrix (ESP32 album art display)";
// Search hits whose length differs more than this are a different recording.
constexpr uint32_t kMaxDurationDiffMs = 3000;
// LRCLIB is community-uploaded, so its responses are untrusted: a reply is
// read only up to this many bytes, and an LRC line may carry this many time tags.
constexpr size_t kMaxResponseBytes = MATRIX_LYRICS_MAX_BYTES;
constexpr size_t kMaxTagsPerLine = 16;

// Reads a stream up to a byte budget, then reports end of data.
class LimitedStream : public Stream {
 public:
  LimitedStream(Stream& inner, size_t budget) : inner_(inner), left_(budget) {}
  bool exhausted() const { return left_ == 0; }
  int available() override { return left_ ? inner_.available() : 0; }
  int read() override {
    if (!left_) return -1;
    const int c = inner_.read();
    if (c >= 0) --left_;
    return c;
  }
  size_t readBytes(char* buffer, size_t length) override {
    const size_t n = inner_.readBytes(buffer, min(length, left_));
    left_ -= n;
    return n;
  }
  int peek() override { return left_ ? inner_.peek() : -1; }
  size_t write(uint8_t) override { return 0; }

 private:
  Stream& inner_;
  size_t left_;
};

String urlEncode(const String& value) {
  static const char* kHex = "0123456789ABCDEF";
  String out;
  out.reserve(value.length() * 3);
  for (char c : value) {
    if (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += c;
    } else {
      out += '%';
      out += kHex[(uint8_t)c >> 4];
      out += kHex[(uint8_t)c & 0xF];
    }
  }
  return out;
}

// Parses "mm:ss", "mm:ss.x", "mm:ss.xx" or "mm:ss.xxx" into ms.
bool parseTimeTag(const char* tag, size_t len, uint32_t& ms) {
  const char* colon = static_cast<const char*>(memchr(tag, ':', len));
  if (!colon || colon == tag) return false;
  uint32_t minutes = 0;
  for (const char* p = tag; p < colon; ++p) {
    if (!isdigit((unsigned char)*p)) return false;
    minutes = minutes * 10 + (*p - '0');
  }
  const char* end = tag + len;
  uint32_t seconds = 0;
  const char* p = colon + 1;
  if (p == end) return false;
  for (; p < end && *p != '.'; ++p) {
    if (!isdigit((unsigned char)*p)) return false;
    seconds = seconds * 10 + (*p - '0');
  }
  uint32_t fraction = 0, scale = 1000;
  if (p < end) {
    for (++p; p < end; ++p) {
      if (!isdigit((unsigned char)*p)) return false;
      scale /= 10;
      fraction += (*p - '0') * scale;
    }
  }
  ms = (minutes * 60 + seconds) * 1000 + fraction;
  return true;
}

// Adds one LRC line; metadata tags like "[ar:...]" are skipped.
void parseLine(const char* line, size_t len, Lyrics& out) {
  std::vector<uint32_t> times;
  size_t pos = 0;
  while (pos < len && line[pos] == '[') {
    const char* close = static_cast<const char*>(memchr(line + pos, ']', len - pos));
    if (!close) break;
    uint32_t ms;
    const size_t tagLen = close - (line + pos + 1);
    if (!parseTimeTag(line + pos + 1, tagLen, ms)) return;
    if (times.size() < kMaxTagsPerLine) times.push_back(ms);
    pos = close - line + 1;
  }
  if (times.empty()) return;
  String text;
  text.concat(line + pos, len - pos);
  text.trim();
  // Repeats share one copy of the text.
  if (!out.addLine(times[0], 0, text)) return;
  for (size_t i = 1; i < times.size(); ++i) out.repeatLastLine(times[i]);
}

// A YAML scalar: plain, 'single-quoted' ('' is a quote) or "double-quoted"
// with backslash escapes (\uXXXX becomes UTF-8).
String yamlScalar(String raw) {
  raw.trim();
  if (raw.length() < 2) return raw;
  const char quote = raw[0];
  if ((quote != '\'' && quote != '"') || raw[raw.length() - 1] != quote) return raw;
  const String body = raw.substring(1, raw.length() - 1);
  String out;
  out.reserve(body.length());
  for (unsigned i = 0; i < body.length(); ++i) {
    const char c = body[i];
    if (quote == '\'' && c == '\'' && i + 1 < body.length() && body[i + 1] == '\'') {
      out += '\'';
      ++i;
    } else if (quote == '"' && c == '\\' && i + 1 < body.length()) {
      const char e = body[++i];
      if (e == 'n') {
        out += ' ';
      } else if (e == 'u' && i + 4 < body.length()) {
        const uint32_t cp = strtoul(body.substring(i + 1, i + 5).c_str(), nullptr, 16);
        i += 4;
        if (cp < 0x80) {
          out += (char)cp;
        } else if (cp < 0x800) {
          out += (char)(0xC0 | (cp >> 6));
          out += (char)(0x80 | (cp & 0x3F));
        } else {
          out += (char)(0xE0 | (cp >> 12));
          out += (char)(0x80 | ((cp >> 6) & 0x3F));
          out += (char)(0x80 | (cp & 0x3F));
        }
      } else {
        out += e;  // \" \\ and anything else: the character itself
      }
    } else {
      out += c;
    }
  }
  return out;
}

// A lyric line of the word file, collected before it is stored.
struct PendingLine {
  bool open = false;
  uint32_t startMs = 0, endMs = 0;
  String text;
  std::vector<std::pair<uint32_t, String>> words;
};

// Stores the line, tying each word to its place in the text; drops the words
// if any cannot be found, so the line falls back to an even sweep.
void storeLine(PendingLine& pending, Lyrics& out) {
  if (!pending.open) return;
  if (!out.addLine(pending.startMs, pending.endMs, pending.text)) {
    pending = PendingLine();
    return;
  }
  int cursor = 0;
  for (const auto& [startMs, text] : pending.words) {
    if (text.isEmpty()) continue;
    const int at = pending.text.indexOf(text, cursor);
    if (at < 0) {
      out.dropWordsOfLastLine();
      break;
    }
    cursor = at + text.length();
    if (!out.addWord({startMs, (uint16_t)at, (uint16_t)cursor})) {
      out.dropWordsOfLastLine();
      break;
    }
  }
  pending = PendingLine();
}

// GETs url and parses the JSON body through filter into doc.
bool getJson(const String& url, JsonDocument& filter, JsonDocument& doc, int& status) {
  NetworkClientSecure tls;
  tls.useBuiltinCACertBundle();
  HTTPClient http;
  http.setTimeout(kHttpTimeoutMs);
  http.useHTTP10(true);  // no chunked encoding, so the body streams straight into the parser
  http.setUserAgent(kUserAgent);
  if (!http.begin(tls, url)) {
    LOG("lyrics: cannot open request");
    status = -1;
    return false;
  }
  status = http.GET();
  if (status != HTTP_CODE_OK) {
    http.end();
    return false;
  }
  if (http.getSize() > (int)kMaxResponseBytes) {
    LOG("lyrics: reply of %d bytes is over MATRIX_LYRICS_MAX_BYTES, skipped", http.getSize());
    http.end();
    return false;
  }
  LimitedStream body(http.getStream(), kMaxResponseBytes);
  const DeserializationError err =
      deserializeJson(doc, body, DeserializationOption::Filter(filter));
  http.end();
  if (body.exhausted()) {
    LOG("lyrics: reply over MATRIX_LYRICS_MAX_BYTES, skipped");
    return false;
  }
  if (err) LOG("lyrics: JSON parse failed: %s", err.c_str());
  return !err;
}

// Fields kept from an LRCLIB record.
void addRecordFields(JsonVariant filter) {
  filter["syncedLyrics"] = true;
  filter["lyricsfile"] = true;
  filter["hasWordSync"] = true;
  filter["duration"] = true;
}

// Word-timed lyrics if the record has them, else line-timed ones.
LyricsPtr fromRecord(JsonObjectConst record) {
  if (record["hasWordSync"] | false) {
    if (LyricsPtr lyrics = parseLyricsFile(record["lyricsfile"] | "")) return lyrics;
  }
  return parseLrc(record["syncedLyrics"] | "");
}

// Exact match on title, artist, album and length.
LyricsPtr fetchExact(const String& query, bool& wordTimed) {
  JsonDocument filter;
  addRecordFields(filter.to<JsonVariant>());
  JsonDocument doc;
  int status;
  if (!getJson(String(MATRIX_LYRICS_URL) + "/api/get?" + query, filter, doc, status)) {
    if (status != HTTP_CODE_NOT_FOUND) LOG("lyrics: lookup HTTP %d", status);
    return nullptr;
  }
  LyricsPtr lyrics = fromRecord(doc.as<JsonObjectConst>());
  wordTimed = lyrics && lyrics->wordTimed;
  return lyrics;
}

// Looser search by title and artist, for albums named differently on
// LRCLIB. Among hits of the right length, word-timed ones win.
LyricsPtr fetchSearch(const String& query, uint32_t durationMs) {
  JsonDocument filter;
  addRecordFields(filter[0].to<JsonObject>());
  JsonDocument doc;
  int status;
  if (!getJson(String(MATRIX_LYRICS_URL) + "/api/search?" + query, filter, doc, status)) {
    LOG("lyrics: search HTTP %d", status);
    return nullptr;
  }
  LyricsPtr lineTimed;
  for (JsonObjectConst hit : doc.as<JsonArrayConst>()) {
    const uint32_t hitMs = (uint32_t)((hit["duration"] | 0.0) * 1000);
    const uint32_t diff = hitMs > durationMs ? hitMs - durationMs : durationMs - hitMs;
    if (diff > kMaxDurationDiffMs) continue;
    LyricsPtr lyrics = fromRecord(hit);
    if (lyrics && lyrics->wordTimed) return lyrics;
    if (lyrics && !lineTimed) lineTimed = lyrics;
  }
  return lineTimed;
}

}  // namespace

String Lyrics::textOf(const LyricLine& line) const {
  String text;
  text.concat(text_.data() + line.textAt, line.textLen);
  return text;
}

bool Lyrics::addLine(uint32_t startMs, uint32_t endMs, const String& text) {
  const size_t textLen = min<size_t>(text.length(), kMaxLineBytes);
  if (lines.size() >= kMaxLines || text_.size() + textLen > kMaxTextBytes) return false;
  LyricLine line;
  line.startMs = startMs;
  line.endMs = endMs;
  line.textAt = text_.size();
  line.textLen = textLen;
  line.wordAt = words.size();
  text_.insert(text_.end(), text.c_str(), text.c_str() + textLen);
  lines.push_back(line);
  return true;
}

bool Lyrics::repeatLastLine(uint32_t startMs) {
  if (lines.empty() || lines.size() >= kMaxLines) return false;
  LyricLine line = lines.back();
  line.startMs = startMs;
  line.wordAt = words.size();
  line.wordCount = 0;
  lines.push_back(line);
  return true;
}

bool Lyrics::addWord(const LyricWord& word) {
  // Words past the line's stored (possibly cut) text would point outside it.
  if (words.size() >= kMaxWords || word.charEnd > lines.back().textLen) return false;
  words.push_back(word);
  ++lines.back().wordCount;
  wordTimed = true;
  return true;
}

void Lyrics::dropWordsOfLastLine() {
  words.resize(lines.back().wordAt);
  lines.back().wordCount = 0;
}

void Lyrics::sortLines() {
  // Lines refer to their text and words by offset, so they can move freely.
  std::stable_sort(lines.begin(), lines.end(),
                   [](const LyricLine& a, const LyricLine& b) { return a.startMs < b.startMs; });
  text_.shrink_to_fit();
  words.shrink_to_fit();
  lines.shrink_to_fit();
}

int Lyrics::indexAt(uint32_t positionMs) const {
  auto after = std::upper_bound(lines.begin(), lines.end(), positionMs,
                                [](uint32_t ms, const LyricLine& line) { return ms < line.startMs; });
  return (int)(after - lines.begin()) - 1;
}

LyricsPtr parseLrc(const char* lrc) {
  auto lyrics = std::make_shared<Lyrics>();
  const char* start = lrc;
  while (*start) {
    const char* end = strchr(start, '\n');
    const size_t len = end ? end - start : strlen(start);
    size_t trimmed = len;
    if (trimmed && start[trimmed - 1] == '\r') --trimmed;
    parseLine(start, trimmed, *lyrics);
    if (!end) break;
    start = end + 1;
  }
  if (lyrics->lines.empty()) return nullptr;
  lyrics->sortLines();
  return lyrics;
}

LyricsPtr parseLyricsFile(const char* yaml) {
  auto lyrics = std::make_shared<Lyrics>();
  PendingLine line;
  bool inLines = false, inWords = false;

  auto finishLine = [&]() {
    storeLine(line, *lyrics);
    inWords = false;
  };

  const char* start = yaml;
  while (*start) {
    const char* end = strchr(start, '\n');
    String raw;
    raw.concat(start, end ? end - start : strlen(start));
    start = end ? end + 1 : start + strlen(start);
    raw.replace("\r", "");

    // Indent, then an optional "- " list marker, then "key: value".
    int indent = 0;
    while (indent < (int)raw.length() && raw[indent] == ' ') ++indent;
    String rest = raw.substring(indent);
    const bool item = rest.startsWith("- ");
    if (item) rest.remove(0, 2);
    const int colon = rest.indexOf(':');
    if (colon < 0) continue;
    const String key = rest.substring(0, colon);
    const String value = rest.substring(colon + 1);

    if (indent == 0 && !item) {
      finishLine();
      inLines = key == "lines";
      continue;
    }
    if (!inLines) continue;

    if (indent == 0 && item) {  // "- text:" opens a lyric line
      finishLine();
      line.open = true;
    }
    if (!line.open) continue;
    std::vector<std::pair<uint32_t, String>>& words = line.words;
    if (key == "words") {
      inWords = true;
    } else if (inWords && item) {  // "  - text:" opens a word
      words.push_back({0, key == "text" ? yamlScalar(value) : String()});
    } else if (inWords && !words.empty() && indent > 2) {
      if (key == "start_ms") words.back().first = value.toInt();
      if (key == "text") words.back().second = yamlScalar(value);
    } else if (key == "text") {
      line.text = yamlScalar(value);
    } else if (key == "start_ms") {
      line.startMs = value.toInt();
    } else if (key == "end_ms") {
      line.endMs = value.toInt();
    }
  }
  finishLine();

  if (lyrics->lines.empty()) return nullptr;
  lyrics->sortLines();
  return lyrics;
}

LyricsPtr fetchLyrics(const String& title, const String& artist, const String& album,
                      uint32_t durationMs) {
  if (title.isEmpty() || artist.isEmpty()) return nullptr;
  const String byName = "track_name=" + urlEncode(title) + "&artist_name=" + urlEncode(artist);
  const String exact = byName + "&album_name=" + urlEncode(album) +
                       "&duration=" + String((durationMs + 500) / 1000);
  bool wordTimed = false;
  LyricsPtr lyrics = fetchExact(exact, wordTimed);
  // The exact match may be line-timed while another upload has word timing.
  if (!wordTimed) {
    if (LyricsPtr found = fetchSearch(byName, durationMs)) {
      if (!lyrics || found->wordTimed) lyrics = found;
    }
  }
  if (lyrics) {
    LOG("lyrics: %u synced lines%s", (unsigned)lyrics->lines.size(),
        lyrics->wordTimed ? ", timed per word" : "");
  } else {
    LOG("lyrics: no synced lyrics found");
  }
  return lyrics;
}
