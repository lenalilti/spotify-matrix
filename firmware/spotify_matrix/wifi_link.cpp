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
  // Modem sleep delays or drops incoming connections (preview page, OTA); the
  // board is mains powered, so keep the radio awake.
  WiFi.setSleep(false);
  // Announce the .local name whenever an address arrives, including a late
  // first connection or a reconnect after the boot timeout.
  static String mdnsName;
  mdnsName = hostname;
  WiFi.onEvent(
      [](arduino_event_id_t, arduino_event_info_t) {
        LOG("wifi: connected, IP %s, RSSI %d dBm", WiFi.localIP().toString().c_str(), WiFi.RSSI());
        static bool mdnsStarted = false;
        if (!mdnsStarted && MDNS.begin(mdnsName.c_str())) {
          MDNS.addService("http", "tcp", 80);
          mdnsStarted = true;
          LOG("wifi: reachable as http://%s.local", mdnsName.c_str());
        }
      },
      ARDUINO_EVENT_WIFI_STA_GOT_IP);
  WiFi.begin(ssid, password);
  LOG("wifi: connecting to \"%s\"", ssid);

  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) delay(250);
  if (WiFi.status() != WL_CONNECTED) {
    LOG("wifi: not connected after %lus, will keep retrying in background",
        (unsigned long)(timeoutMs / 1000));
    return false;
  }
  return true;
}
