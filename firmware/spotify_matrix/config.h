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
// Optional second account, shown only while the first one isn't playing.
#ifndef SPOTIFY_REFRESH_TOKEN_2
#define SPOTIFY_REFRESH_TOKEN_2 ""
#endif
// Account names for the log and preview page.
#ifndef SPOTIFY_ACCOUNT_NAME
#define SPOTIFY_ACCOUNT_NAME "main"
#endif
#ifndef SPOTIFY_ACCOUNT_NAME_2
#define SPOTIFY_ACCOUNT_NAME_2 "second"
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
// Live preview rate on the web page, per open page. Each frame is a request
// to the board, so keep it modest when several phones have the page open.
#ifndef MATRIX_PREVIEW_FPS
#define MATRIX_PREVIEW_FPS 10
#endif
// Password for firmware updates over Wi-Fi (POST /update); empty disables OTA.
#ifndef MATRIX_OTA_PASSWORD
#define MATRIX_OTA_PASSWORD ""
#endif

// --- Behaviour (mirrors the Python script's CLI defaults) --------------------
#ifndef MATRIX_FPS
#define MATRIX_FPS 60
#endif
// Samples per LED along each axis (1-4); 2 = 4 samples, smoother rotation.
#ifndef MATRIX_SUPERSAMPLE
#define MATRIX_SUPERSAMPLE 2
#endif
// Default spin speed; adjustable live from the preview page (saved in NVS).
#ifndef MATRIX_RPM
#define MATRIX_RPM 20
#endif
#ifndef MATRIX_RPM_MAX
#define MATRIX_RPM_MAX 100
#endif
// Record look; all adjustable live from the preview page (saved in NVS).
// Outer lip: 1 = dark rim around the disc, 0 = none.
#ifndef MATRIX_SHOW_RIM
#define MATRIX_SHOW_RIM 1
#endif
// Text layout: 0 = off, 1 = strip below, 2 = curved around disc, 3 = band over disc,
// 4 = box in the middle.
#ifndef MATRIX_TEXT_MODE
#define MATRIX_TEXT_MODE 0
#endif
// When the song text shows: 0 = all the time, 1 = briefly after a song change.
// Messages always stay up.
#ifndef MATRIX_TEXT_SHOW
#define MATRIX_TEXT_SHOW 0
#endif
// Name text: 0 = "Song - Artist", 1 = song only, 2 = artist only.
#ifndef MATRIX_TEXT_CONTENT
#define MATRIX_TEXT_CONTENT 0
#endif
// Scroll speed for names too long to fit, pixels per second.
// Name font, an index into the list on the preview page (0 = Pixel 3x5),
// and capital letter height in pixels (3-16).
#ifndef MATRIX_TEXT_FONT
#define MATRIX_TEXT_FONT 0
#endif
#ifndef MATRIX_TEXT_PX
#define MATRIX_TEXT_PX 5
#endif
// Brief text: seconds it stays up after a song change, then fade time.
#ifndef MATRIX_TEXT_POPUP_S
#define MATRIX_TEXT_POPUP_S 5
#endif
#ifndef MATRIX_TEXT_FADE_MS
#define MATRIX_TEXT_FADE_MS 800
#endif
// Brief text entrance: fade in (the box also slides up this many pixels).
#ifndef MATRIX_TEXT_ENTER_MS
#define MATRIX_TEXT_ENTER_MS 300
#endif
#ifndef MATRIX_TEXT_ENTER_SLIDE_PX
#define MATRIX_TEXT_ENTER_SLIDE_PX 6
#endif
// Long names stay still this long before they start scrolling.
#ifndef MATRIX_TEXT_SCROLL_DELAY_MS
#define MATRIX_TEXT_SCROLL_DELAY_MS 500
#endif
#ifndef MATRIX_TEXT_SCROLL_PX_S
#define MATRIX_TEXT_SCROLL_PX_S 16
#endif
// Text position, pixels from the frame centre, +x right, +y up (page sliders override).
#ifndef MATRIX_TEXT_X
#define MATRIX_TEXT_X 0
#endif
#ifndef MATRIX_TEXT_Y
#define MATRIX_TEXT_Y 0
#endif
// 1 = text drifts around the screen, bouncing off the edges (page overrides).
#ifndef MATRIX_TEXT_DRIFT
#define MATRIX_TEXT_DRIFT 0
#endif
#ifndef MATRIX_TEXT_DRIFT_PX_S
#define MATRIX_TEXT_DRIFT_PX_S 6
#endif
// Karaoke: 1 = synced lyrics instead of the song name (page switch overrides).
#ifndef MATRIX_KARAOKE
#define MATRIX_KARAOKE 0
#endif
// LRCLIB server the lyrics come from.
#ifndef MATRIX_LYRICS_URL
#define MATRIX_LYRICS_URL "https://lrclib.net"
#endif
// Karaoke look: 0 = lines over the record, 1 = full screen, 2 = full screen tilted.
#ifndef MATRIX_KARAOKE_STYLE
#define MATRIX_KARAOKE_STYLE 1
#endif
// Full screen: colour the sung words light up in (0xRRGGBB), or 1 = a random
// colour per line (both default only; the page overrides), and how long each
// character takes to light up (capped by the time until the next line).
#ifndef MATRIX_KARAOKE_COLOR
#define MATRIX_KARAOKE_COLOR 0x40D0FF
#endif
#ifndef MATRIX_KARAOKE_RANDOM_COLOR
#define MATRIX_KARAOKE_RANDOM_COLOR 0
#endif
#ifndef MATRIX_KARAOKE_MS_PER_CHAR
#define MATRIX_KARAOKE_MS_PER_CHAR 70
#endif
// Largest LRCLIB reply read, in bytes; bigger ones are skipped (untrusted input).
#ifndef MATRIX_LYRICS_MAX_BYTES
#define MATRIX_LYRICS_MAX_BYTES (768 * 1024)
#endif
// Shifts lyrics in time; positive shows each line earlier, in ms.
#ifndef MATRIX_KARAOKE_OFFSET_MS
#define MATRIX_KARAOKE_OFFSET_MS 0
#endif
// Most lines a message shows; each line break starts a new one.
#ifndef MATRIX_TEXT_MAX_LINES
#define MATRIX_TEXT_MAX_LINES 4
#endif
// Idle screen (nothing playing): 0 = empty record, 1 = 70s scenes, 2 = blank,
// 3 = fish tank, 4 = orange glow, 5 = uploaded image, 6 = Hanukkiah.
#ifndef MATRIX_IDLE_MODE
#define MATRIX_IDLE_MODE 0
#endif
// Hanukkiah: night of Hanukkah (1-8), also set on the page's Idle tab.
#ifndef MATRIX_HANUKKAH_NIGHT
#define MATRIX_HANUKKAH_NIGHT 1
#endif
// 70s scenes: seconds per scene and cross-fade time.
#ifndef MATRIX_IDLE_SCENE_S
#define MATRIX_IDLE_SCENE_S 20
#endif
#ifndef MATRIX_IDLE_FADE_MS
#define MATRIX_IDLE_FADE_MS 2000
#endif
// Spotify polling. Faster polling risks a rate limit lasting hours.
#ifndef MATRIX_POLL_SECONDS
#define MATRIX_POLL_SECONDS 3
#endif
// Used while paused or stopped, for the first MATRIX_SLEEP_AFTER_SECONDS.
#ifndef MATRIX_IDLE_POLL_SECONDS
#define MATRIX_IDLE_POLL_SECONDS 10
#endif
// Used once nothing has played for MATRIX_SLEEP_AFTER_SECONDS; also how long
// a new session can take to appear.
#ifndef MATRIX_SLEEP_POLL_SECONDS
#define MATRIX_SLEEP_POLL_SECONDS 60
#endif
#ifndef MATRIX_SLEEP_AFTER_SECONDS
#define MATRIX_SLEEP_AFTER_SECONDS 300
#endif
// Default for the preview page's test-pattern switch.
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
// Brightness, colour order, clock and driver below are defaults only: the
// preview page's Panel section overrides them and saves to NVS.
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
// HUB75 clock: 8, 10, 16 or 20 MHz. Lower helps with long or noisy ribbons.
#ifndef MATRIX_CLOCK_MHZ
#define MATRIX_CLOCK_MHZ 10
#endif
// Cycles OE stays off around latch; 0 = library default. Raise for ghosting.
#ifndef MATRIX_LATCH_BLANKING
#define MATRIX_LATCH_BLANKING 0
#endif
// Which source channel feeds the panel's R, G, B inputs, e.g. "RBG".
// Row addressing: 0 = standard 1/32 scan, 1 = 1/16 scan, 2 = 1/16 bit-swapped.
#ifndef MATRIX_SCAN_MODE
#define MATRIX_SCAN_MODE 0
#endif
// 1/16 modes only: data segment width (0 = full width, or 8/16/32).
#ifndef MATRIX_SCAN_SEGMENT
#define MATRIX_SCAN_SEGMENT 0
#endif
#ifndef MATRIX_SCAN_SWAP_HALVES
#define MATRIX_SCAN_SWAP_HALVES 0
#endif
// Picture shift on the panel in pixels (-8..8), e.g. -1 if it sits one column right.
#ifndef MATRIX_OFFSET_X
#define MATRIX_OFFSET_X 0
#endif
#ifndef MATRIX_OFFSET_Y
#define MATRIX_OFFSET_Y 0
#endif
// Bits per colour channel (4-8): fewer is faster, 8 is smoothest. Live on the Panel tab.
#ifndef MATRIX_COLOR_DEPTH_BITS
#define MATRIX_COLOR_DEPTH_BITS 7
#endif
// Setup Wi-Fi the board opens when no known network is in range. Without a
// password of 8+ characters here, the board makes up one and shows it on the panel.
#ifndef MATRIX_SETUP_AP_SSID
#define MATRIX_SETUP_AP_SSID "Spotify-Matrix-Setup"
#endif
#ifndef MATRIX_SETUP_AP_PASSWORD
#define MATRIX_SETUP_AP_PASSWORD ""
#endif
#ifndef MATRIX_COLOR_ORDER
#define MATRIX_COLOR_ORDER "RGB"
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
