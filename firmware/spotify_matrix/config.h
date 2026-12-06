#pragma once

// Build-time configuration. Values come from env_config.h, which
// tools/firmware.py generates from the repo's .env. Every setting below has a
// default, so the firmware builds (and shows the idle/test screen) before any
// credentials exist.

#if __has_include("env_config.h")
#include "env_config.h"
#endif

// --- Credentials (strings, empty = not configured) ---------------------------
#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif
#ifndef SPOTIFY_CLIENT_ID
#define SPOTIFY_CLIENT_ID ""
#endif
#ifndef SPOTIFY_CLIENT_SECRET
#define SPOTIFY_CLIENT_SECRET ""
#endif
#ifndef SPOTIFY_REFRESH_TOKEN
#define SPOTIFY_REFRESH_TOKEN ""
#endif

// --- Network -----------------------------------------------------------------
#ifndef MATRIX_HOSTNAME
#define MATRIX_HOSTNAME "spotify-matrix"
#endif
#ifndef MATRIX_WIFI_CONNECT_TIMEOUT_S
#define MATRIX_WIFI_CONNECT_TIMEOUT_S 20
#endif
#ifndef MATRIX_PREVIEW_ENABLED
#define MATRIX_PREVIEW_ENABLED 1
#endif

// --- Behaviour (mirrors the Python script's CLI defaults) --------------------
#ifndef MATRIX_FPS
#define MATRIX_FPS 20
#endif
#ifndef MATRIX_RPM
#define MATRIX_RPM 20
#endif
#ifndef MATRIX_POLL_SECONDS
#define MATRIX_POLL_SECONDS 2
#endif
#ifndef MATRIX_TEST_PATTERN
#define MATRIX_TEST_PATTERN 0
#endif
// Smallest album-art edge (px) worth downloading; Spotify offers 64/300/640.
#ifndef MATRIX_ART_MIN_SOURCE_PX
#define MATRIX_ART_MIN_SOURCE_PX 64
#endif
#ifndef MATRIX_ART_MAX_BYTES
#define MATRIX_ART_MAX_BYTES (512 * 1024)
#endif

// --- Panel -------------------------------------------------------------------
#ifndef MATRIX_PANEL_ENABLED
#define MATRIX_PANEL_ENABLED 1
#endif
#ifndef MATRIX_PANEL_WIDTH
#define MATRIX_PANEL_WIDTH 64
#endif
#ifndef MATRIX_PANEL_HEIGHT
#define MATRIX_PANEL_HEIGHT 64
#endif
#ifndef MATRIX_CHAIN_LENGTH
#define MATRIX_CHAIN_LENGTH 1
#endif
// Percent, 0-100, like the Python --brightness flag.
#ifndef MATRIX_BRIGHTNESS
#define MATRIX_BRIGHTNESS 50
#endif
// Set to 1 for panels with FM6126A driver chips (blank/garbled with default).
#ifndef MATRIX_DRIVER_FM6126A
#define MATRIX_DRIVER_FM6126A 0
#endif
#ifndef MATRIX_CLOCK_PHASE
#define MATRIX_CLOCK_PHASE 1
#endif

// HUB75 pins for the Waveshare ESP32-S3-RGB-Matrix board.
#ifndef MATRIX_PIN_R1
#define MATRIX_PIN_R1 4
#endif
#ifndef MATRIX_PIN_G1
#define MATRIX_PIN_G1 5
#endif
#ifndef MATRIX_PIN_B1
#define MATRIX_PIN_B1 6
#endif
#ifndef MATRIX_PIN_R2
#define MATRIX_PIN_R2 7
#endif
#ifndef MATRIX_PIN_G2
#define MATRIX_PIN_G2 15
#endif
#ifndef MATRIX_PIN_B2
#define MATRIX_PIN_B2 16
#endif
#ifndef MATRIX_PIN_A
#define MATRIX_PIN_A 18
#endif
#ifndef MATRIX_PIN_B
#define MATRIX_PIN_B 8
#endif
#ifndef MATRIX_PIN_C
#define MATRIX_PIN_C 3
#endif
#ifndef MATRIX_PIN_D
#define MATRIX_PIN_D 42
#endif
#ifndef MATRIX_PIN_E
#define MATRIX_PIN_E 9
#endif
#ifndef MATRIX_PIN_LAT
#define MATRIX_PIN_LAT 40
#endif
#ifndef MATRIX_PIN_OE
#define MATRIX_PIN_OE 2
#endif
#ifndef MATRIX_PIN_CLK
#define MATRIX_PIN_CLK 41
#endif
