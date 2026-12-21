#include "spotify_client.h"

#include <ArduinoJson.h>
#include <Preferences.h>
#include <base64.h>
#include <esp_heap_caps.h>

#include "log.h"

namespace {

constexpr const char* kTokenUrl = "https://accounts.spotify.com/api/token";
constexpr const char* kNowPlayingUrl =
    "https://api.spotify.com/v1/me/player/currently-playing?additional_types=track,episode";
constexpr const char* kPrefsSeedHash = "seed_hash";
constexpr const char* kPrefsRefresh = "refresh";
constexpr uint32_t kHttpTimeoutMs = 10000;
constexpr uint32_t kTokenSafetyMarginMs = 60 * 1000;
constexpr uint32_t kDefaultRetryAfterS = 5;
// A token request that fails before reaching Spotify (no HTTP status, e.g. no
// internal RAM for the TLS handshake) is retried once after this pause. It
// sent nothing to Spotify, so it costs nothing against the rate limit.
constexpr uint32_t kConnectRetryMs = 3000;

// FNV-1a: detects when a new refresh token was flashed, without storing it twice.
uint32_t hashString(const char* s) {
  uint32_t h = 2166136261u;
  while (*s) h = (h ^ (uint8_t)*s++) * 16777619u;
  return h;
}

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

// Smallest image whose short edge is >= minEdge, else the largest one.
String pickImageUrl(JsonArrayConst images, int minEdge) {
  String best;
  int bestEdge = -1;
  bool bestFits = false;
  for (JsonObjectConst image : images) {
    const int edge = min(image["width"] | 0, image["height"] | 0);
    const bool fits = edge >= minEdge;
    const bool better = bestEdge < 0 || (fits && !bestFits) ||
                        (fits && bestFits && edge < bestEdge) ||
                        (!fits && !bestFits && edge > bestEdge);
    if (better) {
      best = image["url"].as<String>();
      bestEdge = edge;
      bestFits = fits;
    }
  }
  return best;
}

}  // namespace

SpotifyClient::SpotifyClient(const char* label, const char* clientId, const char* clientSecret,
                             const char* seedRefreshToken, int minImageEdge,
                             const char* prefsNamespace)
    : label_(label),
      clientId_(clientId),
      clientSecret_(clientSecret),
      seedRefreshToken_(seedRefreshToken),
      minImageEdge_(minImageEdge),
      prefsNamespace_(prefsNamespace) {}

void SpotifyClient::begin() {
  apiTls_.useBuiltinCACertBundle();
  if (!configured()) return;

  // Prefer a token Spotify rotated earlier, unless a different one was flashed.
  Preferences prefs;
  prefs.begin(prefsNamespace_, false);
  const uint32_t seedHash = hashString(seedRefreshToken_);
  if (prefs.getUInt(kPrefsSeedHash, 0) == seedHash && prefs.isKey(kPrefsRefresh)) {
    refreshToken_ = prefs.getString(kPrefsRefresh);
  } else {
    refreshToken_ = seedRefreshToken_;
    prefs.putUInt(kPrefsSeedHash, seedHash);
    prefs.putString(kPrefsRefresh, refreshToken_);
  }
  prefs.end();
}

bool SpotifyClient::configured() const {
  return *clientId_ && *clientSecret_ && *seedRefreshToken_;
}

void SpotifyClient::storeRefreshToken(const String& token) {
  if (token.isEmpty() || token == refreshToken_) return;
  refreshToken_ = token;
  Preferences prefs;
  prefs.begin(prefsNamespace_, false);
  prefs.putString(kPrefsRefresh, refreshToken_);
  prefs.end();
  LOG("spotify[%s]: stored rotated refresh token", label_);
}

bool SpotifyClient::refreshAccessToken() {
  if (requestToken()) return true;
  if (!lastTokenUnreached_) return false;
  LOG("spotify[%s]: token request never reached Spotify, retrying in %lu ms", label_,
      (unsigned long)kConnectRetryMs);
  delay(kConnectRetryMs);
  return requestToken();
}

bool SpotifyClient::requestToken() {
  lastTokenUnreached_ = false;
  NetworkClientSecure tls;
  tls.useBuiltinCACertBundle();
  HTTPClient http;
  http.setTimeout(kHttpTimeoutMs);
  if (!http.begin(tls, kTokenUrl)) {
    lastError_ = "could not open token request";
    return false;
  }

  const String credentials = String(clientId_) + ":" + clientSecret_;
  http.addHeader("Authorization", "Basic " + base64::encode(credentials));
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  ++tokenCalls_;
  const int status =
      http.POST("grant_type=refresh_token&refresh_token=" + urlEncode(refreshToken_));
  const String body = http.getString();
  http.end();

  if (status != HTTP_CODE_OK) {
    // Negative status: the connection failed, usually for lack of internal RAM.
    lastTokenUnreached_ = status < 0;
    LOG("spotify[%s]: token refresh failed, HTTP %d (%s): %s, internal heap %u, largest block %u",
        label_, status, HTTPClient::errorToString(status).c_str(), body.c_str(),
        (unsigned)ESP.getFreeHeap(),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    lastError_ = "token refresh failed, HTTP " + String(status);
    if (status < 0) lastError_ += " (" + HTTPClient::errorToString(status) + ")";
    return false;
  }

  JsonDocument doc;
  if (deserializeJson(doc, body)) {
    LOG("spotify[%s]: token response is not JSON", label_);
    lastError_ = "token response is not JSON";
    return false;
  }
  accessToken_ = doc["access_token"].as<String>();
  const uint32_t expiresInMs = (doc["expires_in"] | 3600) * 1000UL;
  accessExpiresAtMs_ = millis() + expiresInMs - kTokenSafetyMarginMs;
  storeRefreshToken(doc["refresh_token"] | "");
  LOG("spotify[%s]: access token refreshed", label_);
  return !accessToken_.isEmpty();
}

PollResult SpotifyClient::pollNowPlaying(NowPlaying& out) {
  retryAfterMs_ = 0;
  lastError_ = "";
  if (!configured()) {
    lastError_ = "credentials missing";
    return PollResult::kError;
  }
  const bool expired = (int32_t)(millis() - accessExpiresAtMs_) >= 0;
  if ((accessToken_.isEmpty() || expired) && !refreshAccessToken()) return PollResult::kError;
  return requestNowPlaying(out, true);
}

PollResult SpotifyClient::requestNowPlaying(NowPlaying& out, bool allowRefresh) {
  static const char* kCollectedHeaders[] = {"Retry-After"};
  apiHttp_.setReuse(true);
  apiHttp_.setTimeout(kHttpTimeoutMs);
  if (!apiHttp_.begin(apiTls_, kNowPlayingUrl)) {
    lastError_ = "could not open currently-playing request";
    return PollResult::kError;
  }
  apiHttp_.collectHeaders(kCollectedHeaders, 1);
  apiHttp_.addHeader("Authorization", "Bearer " + accessToken_);

  ++apiCalls_;
  const int status = apiHttp_.GET();
  const uint32_t receivedAtMs = millis();
  if (status == HTTP_CODE_NO_CONTENT) {
    apiHttp_.end();
    return PollResult::kNothing;
  }
  if (status == HTTP_CODE_UNAUTHORIZED && allowRefresh) {
    apiHttp_.end();
    return refreshAccessToken() ? requestNowPlaying(out, false) : PollResult::kError;
  }
  if (status == 429) {
    const long seconds = apiHttp_.header("Retry-After").toInt();
    retryAfterMs_ = (seconds > 0 ? seconds : kDefaultRetryAfterS) * 1000UL;
    apiHttp_.end();
    LOG("spotify[%s]: HTTP 429, Retry-After %lu s", label_, retryAfterMs_ / 1000UL);
    return PollResult::kRateLimited;
  }
  const String body = apiHttp_.getString();
  apiHttp_.end();
  if (status != HTTP_CODE_OK) {
    LOG("spotify[%s]: currently-playing HTTP %d: %s", label_, status, body.c_str());
    lastError_ = "currently-playing HTTP " + String(status);
    return PollResult::kError;
  }

  // Keep only the fields we use; the full response carries large market lists.
  JsonDocument filter;
  filter["is_playing"] = true;
  filter["progress_ms"] = true;
  JsonObject item = filter["item"].to<JsonObject>();
  item["id"] = true;
  item["uri"] = true;
  item["type"] = true;
  item["name"] = true;
  item["duration_ms"] = true;
  item["album"]["name"] = true;
  item["artists"][0]["name"] = true;
  item["show"]["name"] = true;
  // to<JsonObject>() creates the nested path; a plain JsonVariant would stay unlinked.
  auto keepImageFields = [](JsonObject image) {
    image["url"] = true;
    image["width"] = true;
    image["height"] = true;
  };
  keepImageFields(item["album"]["images"][0].to<JsonObject>());  // tracks
  keepImageFields(item["images"][0].to<JsonObject>());           // podcast episodes

  JsonDocument doc;
  if (DeserializationError err = deserializeJson(doc, body, DeserializationOption::Filter(filter))) {
    LOG("spotify[%s]: JSON parse failed: %s", label_, err.c_str());
    lastError_ = String("JSON parse failed: ") + err.c_str();
    return PollResult::kError;
  }

  JsonObjectConst track = doc["item"];
  if (track.isNull()) return PollResult::kNothing;

  const bool isTrack = track["type"] == "track";
  JsonArrayConst images = isTrack ? track["album"]["images"] : track["images"];
  out.imageUrl = pickImageUrl(images, minImageEdge_);
  if (out.imageUrl.isEmpty()) {
    LOG("spotify: \"%s\" has no cover image", (const char*)(track["name"] | "?"));
    return PollResult::kNothing;
  }

  out.key = track["id"] | "";
  if (out.key.isEmpty()) out.key = track["uri"] | "";
  if (out.key.isEmpty()) out.key = out.imageUrl;
  out.title = track["name"] | "";
  out.artist = isTrack ? (track["artists"][0]["name"] | "") : (track["show"]["name"] | "");
  out.album = isTrack ? (track["album"]["name"] | "") : "";
  out.isTrack = isTrack;
  out.isPlaying = doc["is_playing"] | false;
  out.progressMs = doc["progress_ms"] | 0;
  out.durationMs = track["duration_ms"] | 0;
  out.receivedAtMs = receivedAtMs;
  return PollResult::kPlaying;
}
