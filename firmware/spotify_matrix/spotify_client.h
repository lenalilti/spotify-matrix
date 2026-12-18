#pragma once

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>

struct NowPlaying {
  String key;       // track/episode id; changes when the art should change
  String imageUrl;  // best-fitting cover image
  String title;
  String artist;
  bool isPlaying = false;
};

enum class PollResult { kPlaying, kNothing, kRateLimited, kError };

// Spotify Web API client for one account, using a refresh token obtained once
// on a computer (see README). Refresh tokens rotated by Spotify are persisted
// to NVS under prefsNamespace, so each account needs its own (max 15 chars).
class SpotifyClient {
 public:
  SpotifyClient(const char* label, const char* clientId, const char* clientSecret,
                const char* seedRefreshToken, int minImageEdge, const char* prefsNamespace);

  // Account name for logs and the preview page.
  const char* label() const { return label_; }

  void begin();
  bool configured() const;
  PollResult pollNowPlaying(NowPlaying& out);
  uint32_t retryAfterMs() const { return retryAfterMs_; }
  // Why the last poll returned kError; empty otherwise.
  const String& lastError() const { return lastError_; }
  // Requests sent since boot, to check the poll rate.
  uint32_t apiCalls() const { return apiCalls_; }
  uint32_t tokenCalls() const { return tokenCalls_; }

  // Frees the kept-alive API TLS session. TLS buffers live in internal RAM,
  // which only fits one session at a time, so call this before other HTTPS.
  void closeConnection() { apiTls_.stop(); }

 private:
  bool refreshAccessToken();
  PollResult requestNowPlaying(NowPlaying& out, bool allowRefresh);
  void storeRefreshToken(const String& token);

  const char* label_;
  const char* clientId_;
  const char* clientSecret_;
  const char* seedRefreshToken_;
  int minImageEdge_;
  const char* prefsNamespace_;

  String refreshToken_;
  String accessToken_;
  uint32_t accessExpiresAtMs_ = 0;
  uint32_t retryAfterMs_ = 0;
  String lastError_;
  uint32_t apiCalls_ = 0;
  uint32_t tokenCalls_ = 0;

  NetworkClientSecure apiTls_;  // kept alive between polls
  HTTPClient apiHttp_;
};
