#pragma once

#include <Arduino.h>

// Timestamped serial log line.
#define LOG(fmt, ...) Serial.printf("[%8lu] " fmt "\n", millis(), ##__VA_ARGS__)
