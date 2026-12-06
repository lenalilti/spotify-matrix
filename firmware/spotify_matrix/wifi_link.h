#pragma once

#include <stdint.h>

// Connects in station mode and lets the core auto-reconnect afterwards.
// Returns false if credentials are missing or the first connect times out.
bool connectWifi(const char* ssid, const char* password, const char* hostname,
                 uint32_t timeoutMs);
