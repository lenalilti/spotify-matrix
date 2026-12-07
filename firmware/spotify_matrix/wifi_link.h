#pragma once

#include <Arduino.h>
#include <DNSServer.h>
#include <WiFiMulti.h>

#include <mutex>
#include <vector>

// Wi-Fi station with remembered networks and a setup fallback.
//
// Joins whichever known network is in range: the .env one plus any saved
// from the web page. If none connects at boot, it also opens its own access
// point (MATRIX_SETUP_AP_SSID) with a captive portal, so a phone can pick a
// new network without a PC. The access point closes once the board is online.
class WifiLink {
 public:
  static constexpr size_t kMaxSaved = 5;

  void begin(const char* defaultSsid, const char* defaultPassword, const char* hostname,
             uint32_t timeoutMs);
  // Call often from one task: answers captive-portal DNS and retries networks.
  void loop();

  bool online() const;
  bool setupMode() const { return setupMode_; }
  String setupSsid() const;
  // WPA2 password of the setup Wi-Fi: MATRIX_SETUP_AP_PASSWORD, or a random
  // one generated once per board and shown on the panel in setup mode.
  String setupPassword() const { return setupPassword_; }
  bool isOwnHost(const String& host) const;  // .local name, station IP or setup IP

  std::vector<String> savedNetworks() const;
  // Persists; replaces the password if the network is already saved.
  // Returns false when the list is full or the name is empty. Call from the
  // same task as loop().
  bool saveNetwork(const String& ssid, const String& password);
  void forgetNetwork(const String& ssid);  // same task as loop()

 private:
  struct Network {
    String ssid, password;
  };
  void loadSaved();
  void persist();
  void rebuildMulti();
  void startSetupPortal();
  void stopSetupPortal();
  void loadSetupPassword();

  String hostname_;
  String defaultSsid_, defaultPassword_;
  std::vector<Network> saved_;
  mutable std::mutex mutex_;  // guards saved_ (web server vs loop)
  WiFiMulti* multi_ = nullptr;
  DNSServer dns_;
  bool setupMode_ = false;
  String setupPassword_;
  uint32_t lastRetryMs_ = 0;
};
