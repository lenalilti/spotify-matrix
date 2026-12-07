#include "wifi_link.h"

#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>

#include "config.h"
#include "log.h"

namespace {

constexpr const char* kPrefsNamespace = "wifi";
constexpr uint16_t kDnsPort = 53;
// While the setup portal is open, look for known networks this often. A scan
// briefly interrupts the access point, so not too often.
constexpr uint32_t kSetupRetryMs = 60000;
constexpr uint32_t kRetryConnectMs = 8000;
// Generated setup password: long enough to resist offline guessing, and
// without look-alike characters (0/o, 1/l/i) so it reads well on the panel.
constexpr size_t kSetupPasswordLen = 12;
constexpr char kSetupPasswordChars[] = "abcdefghjkmnpqrstuvwxyz23456789";

String savedKey(char kind, size_t i) { return String(kind) + i; }

}  // namespace

void WifiLink::begin(const char* defaultSsid, const char* defaultPassword, const char* hostname,
                     uint32_t timeoutMs) {
  hostname_ = hostname;
  defaultSsid_ = defaultSsid;
  defaultPassword_ = defaultPassword;
  loadSaved();

  WiFi.mode(WIFI_STA);
  WiFi.setHostname(hostname);
  WiFi.setAutoReconnect(true);
  // Modem sleep delays or drops incoming connections (preview page, OTA); the
  // board is mains powered, so keep the radio awake.
  WiFi.setSleep(false);

  // Announce the .local name whenever an address arrives, including a late
  // first connection or a reconnect.
  WiFi.onEvent(
      [this](arduino_event_id_t, arduino_event_info_t) {
        LOG("wifi: connected to \"%s\", IP %s, RSSI %d dBm", WiFi.SSID().c_str(),
            WiFi.localIP().toString().c_str(), WiFi.RSSI());
        static bool mdnsStarted = false;
        if (!mdnsStarted && MDNS.begin(hostname_.c_str())) {
          MDNS.addService("http", "tcp", 80);
          mdnsStarted = true;
          LOG("wifi: reachable as http://%s.local", hostname_.c_str());
        }
      },
      ARDUINO_EVENT_WIFI_STA_GOT_IP);

  rebuildMulti();
  if (multi_->run(timeoutMs) == WL_CONNECTED) return;
  LOG("wifi: no known network after %lus", (unsigned long)(timeoutMs / 1000));
  startSetupPortal();
}

void WifiLink::loop() {
  if (!setupMode_) return;
  dns_.processNextRequest();
  if (online()) {
    stopSetupPortal();
    return;
  }
  if (millis() - lastRetryMs_ >= kSetupRetryMs) {
    lastRetryMs_ = millis();
    multi_->run(kRetryConnectMs);
  }
}

bool WifiLink::online() const { return WiFi.status() == WL_CONNECTED; }

String WifiLink::setupSsid() const { return MATRIX_SETUP_AP_SSID; }

bool WifiLink::isOwnHost(const String& host) const {
  if (host == hostname_ + ".local") return true;
  if (online() && host == WiFi.localIP().toString()) return true;
  return setupMode_ && host == WiFi.softAPIP().toString();
}

std::vector<String> WifiLink::savedNetworks() const {
  std::lock_guard<std::mutex> lock(mutex_);
  std::vector<String> names;
  for (const Network& n : saved_) names.push_back(n.ssid);
  return names;
}

bool WifiLink::saveNetwork(const String& ssid, const String& password) {
  if (ssid.isEmpty()) return false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    bool found = false;
    for (Network& n : saved_) {
      if (n.ssid == ssid) {
        n.password = password;
        found = true;
      }
    }
    if (!found) {
      if (saved_.size() >= kMaxSaved) return false;
      saved_.push_back({ssid, password});
    }
  }
  persist();
  rebuildMulti();
  lastRetryMs_ = millis() - kSetupRetryMs;  // in setup mode, try it straight away
  LOG("wifi: saved network \"%s\"", ssid.c_str());
  return true;
}

void WifiLink::forgetNetwork(const String& ssid) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (size_t i = 0; i < saved_.size(); ++i) {
      if (saved_[i].ssid == ssid) {
        saved_.erase(saved_.begin() + i);
        break;
      }
    }
  }
  persist();
  rebuildMulti();
  LOG("wifi: forgot network \"%s\"", ssid.c_str());
}

void WifiLink::loadSaved() {
  Preferences prefs;
  prefs.begin(kPrefsNamespace, true);
  const size_t count = min<size_t>(prefs.getUChar("count", 0), kMaxSaved);
  std::lock_guard<std::mutex> lock(mutex_);
  saved_.clear();
  for (size_t i = 0; i < count; ++i) {
    saved_.push_back({prefs.getString(savedKey('s', i).c_str(), ""),
                      prefs.getString(savedKey('p', i).c_str(), "")});
  }
  prefs.end();
}

void WifiLink::persist() {
  std::lock_guard<std::mutex> lock(mutex_);
  Preferences prefs;
  prefs.begin(kPrefsNamespace, false);
  for (size_t i = 0; i < kMaxSaved; ++i) {
    prefs.remove(savedKey('s', i).c_str());
    prefs.remove(savedKey('p', i).c_str());
  }
  prefs.putUChar("count", saved_.size());
  for (size_t i = 0; i < saved_.size(); ++i) {
    prefs.putString(savedKey('s', i).c_str(), saved_[i].ssid);
    prefs.putString(savedKey('p', i).c_str(), saved_[i].password);
  }
  prefs.end();
}

void WifiLink::rebuildMulti() {
  // WiFiMulti cannot remove entries, so start from a fresh one.
  delete multi_;
  multi_ = new WiFiMulti();
  if (!defaultSsid_.isEmpty()) multi_->addAP(defaultSsid_.c_str(), defaultPassword_.c_str());
  std::lock_guard<std::mutex> lock(mutex_);
  for (const Network& n : saved_) multi_->addAP(n.ssid.c_str(), n.password.c_str());
}

void WifiLink::startSetupPortal() {
  WiFi.mode(WIFI_AP_STA);  // keep the station side so known networks can still join
  loadSetupPassword();
  WiFi.softAP(MATRIX_SETUP_AP_SSID, setupPassword_.c_str());  // never open
  // Answer every DNS lookup with our address so phones show the setup page.
  dns_.start(kDnsPort, "*", WiFi.softAPIP());
  setupMode_ = true;
  lastRetryMs_ = millis();
  LOG("wifi: setup portal open: join \"%s\" (password on the panel) and open http://%s/",
      MATRIX_SETUP_AP_SSID, WiFi.softAPIP().toString().c_str());
}

// A configured password must meet WPA2's 8-character minimum; otherwise use a
// random one, generated once and kept so phones can remember it.
void WifiLink::loadSetupPassword() {
  if (strlen(MATRIX_SETUP_AP_PASSWORD) >= 8) {
    setupPassword_ = MATRIX_SETUP_AP_PASSWORD;
    return;
  }
  Preferences prefs;
  prefs.begin(kPrefsNamespace, false);
  setupPassword_ = prefs.getString("ap_pass", "");
  if (setupPassword_.length() != kSetupPasswordLen) {
    constexpr size_t kAlphabet = sizeof(kSetupPasswordChars) - 1;
    setupPassword_ = "";
    for (size_t i = 0; i < kSetupPasswordLen; ++i) {
      setupPassword_ += kSetupPasswordChars[esp_random() % kAlphabet];  // hardware RNG
    }
    prefs.putString("ap_pass", setupPassword_);
  }
  prefs.end();
}

void WifiLink::stopSetupPortal() {
  dns_.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  setupMode_ = false;
  LOG("wifi: online, setup portal closed");
}
