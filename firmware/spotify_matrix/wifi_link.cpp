#include "wifi_link.h"

#include <ESPmDNS.h>
#include <WiFi.h>

#include "log.h"

bool connectWifi(const char* ssid, const char* password, const char* hostname,
                 uint32_t timeoutMs) {
  if (!*ssid) {
    LOG("wifi: WIFI_SSID not set in .env, staying offline");
    return false;
  }

  WiFi.mode(WIFI_STA);
  WiFi.setHostname(hostname);
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid, password);
  LOG("wifi: connecting to \"%s\"", ssid);

  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) delay(250);
  if (WiFi.status() != WL_CONNECTED) {
    LOG("wifi: not connected after %lus, will keep retrying in background",
        (unsigned long)(timeoutMs / 1000));
    return false;
  }

  LOG("wifi: connected, IP %s, RSSI %d dBm", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  if (MDNS.begin(hostname)) {
    MDNS.addService("http", "tcp", 80);
    LOG("wifi: reachable as http://%s.local", hostname);
  }
  return true;
}
