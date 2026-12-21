# Spotify Matrix

Shows the current Spotify album art on a 64x64 RGB matrix as a circular record. The album art is the record surface itself: it is cropped to a disk, spun while Spotify reports playback as active, and left stopped at the current angle when paused.

This uses Spotify's Web API `currently-playing` endpoint, not the browser-only Web Playback SDK. The first run opens Spotify OAuth, then the script stores a refresh token in `.cache/spotify_token.json`.

There are two runtimes that share one `.env`:

- **ESP32 firmware** (`firmware/`) for the Waveshare ESP32-S3-RGB-Matrix board driving a HUB75 64x64 panel. Runs standalone over Wi-Fi.
- **Python script** (`spotify_matrix.py`) for a Raspberry Pi with an RGB matrix HAT. It is also used on a computer to get the Spotify refresh token for the ESP32.

## Files

- `firmware/spotify_matrix/` - ESP32 Arduino sketch (one module per concern: Spotify client, poller, album art, renderer, panel output, Wi-Fi, preview server).
- `tools/firmware.py` - generates the firmware config from `.env`, then builds, flashes and monitors.
- `spotify_matrix.py` - Pi runtime script and Spotify auth helper.
- `.env` - local credentials and settings, ignored by Git.
- `.env.example` - template listing every setting.
- `requirements.txt` - Python dependencies, excluding the hardware-specific RGB matrix bindings.

## ESP32 firmware

### One-time setup

1. Install [arduino-cli](https://arduino.github.io/arduino-cli/), the ESP32 core and libraries:

   ```bash
   arduino-cli core install esp32:esp32
   arduino-cli lib install "ESP32 HUB75 LED MATRIX PANEL DMA Display" "Adafruit GFX Library" ArduinoJson JPEGDEC
   ```

2. Copy `.env.example` to `.env` and fill in Wi-Fi (2.4 GHz), Spotify client ID/secret and `MATRIX_UPLOAD_PORT`.
3. Get a Spotify refresh token once on your computer (see [Spotify setup](#spotify-setup)):

   ```bash
   pip install -r requirements.txt
   python spotify_matrix.py --auth-only
   ```

   This saves `.cache/spotify_token.json`; `tools/firmware.py` picks the refresh token up from there. You can also put it in `.env` as `SPOTIFY_REFRESH_TOKEN`.

### Build and flash

```bash
python tools/firmware.py flash     # build, upload, then show the serial log
python tools/firmware.py build     # compile only
python tools/firmware.py monitor   # serial log only
```

Secrets are compiled in from the generated, gitignored `firmware/spotify_matrix/env_config.h`. Re-flash after changing `.env`.

### Using it

- Once on Wi-Fi, open `http://spotify-matrix.local/` (or the IP from the serial log) for a live browser preview of the panel. This works without a panel attached. The preview runs at `MATRIX_PREVIEW_FPS` (10 by default) and pauses while the page is hidden, so several phones can keep it open without starving the board's memory.
- The preview page has a speed slider (0-100 RPM, with 33⅓/45/78 presets). The chosen speed is saved on the board and overrides `MATRIX_RPM`, which is only the starting default. Scripts can use `GET /settings` and `POST /settings` with `rpm=<value>`.
- The **Text** tab sets how the song name and messages look. *Layout*: under a smaller disc, curved around it (turning with the record), in a dark band across it, or in a rounded box (title, artist underneath). *Show song*: all the time, or for a few seconds after each song change, then fading out (messages always stay up). Long lines scroll. *Left / right* and *Down / up* place the text (0, 0 is the middle of the matrix), and *Drift around* makes it bounce slowly around the screen. Pick a font (pixel fonts, or smooth Sans/Serif/Mono) and a size slider for the capital height; pixel fonts are sharpest at their native size, other sizes are anti-aliased. Accented letters lose their accents. Hebrew is supported (song names and messages): it reads right to left, Latin words and numbers inside it stay left to right, and it uses the Pixel 5x7 font (the only one with Hebrew letters) at the chosen size; vowel points are dropped. Other scripts show as `?`. API: `GET/POST /display` with `showRim`, `textMode` (0-4), `textShow` (0-1), `textContent` (0-2), `textFont` (index into `fonts`), `textPx` (3-16), `textX` and `textY` (-32 to 32), `textDrift` (0-1), `karaoke` (0-1).
- **Karaoke** (switch on the **Text** tab): shows the lyric line playing now, with the next line dimmed underneath, in the chosen layout (a band if the layout is Off). Lyrics come from [LRCLIB](https://lrclib.net), a free community database, looked up once per song; Spotify's own API has no lyrics. Songs without synced lyrics there show the song name as usual. Timing follows Spotify's playback position, counted forward between polls; if lines run early or late, set `MATRIX_KARAOKE_OFFSET_MS` (positive shows them earlier). `/status` reports `lyrics_lines` for the current song. *Karaoke look* picks lines over the record, or full screen: no record or song name, lyrics wrapped to the panel width so a whole line is readable at once, the sung line lighting up word by word (in `MATRIX_KARAOKE_COLOR`) while the next lines wait below and past ones fade out above, gliding up at each new line. *Full screen, tilted* lays the same text on a receding plane. When LRCLIB has word timing for the song (common for recent hits), each word lights up as it is sung, held notes included; the board prefers such uploads. Otherwise the highlight sweeps evenly across the line (`MATRIX_KARAOKE_MS_PER_CHAR`). `/status` → `lyrics_word_timed` tells which. *Karaoke colour* sets the light-up colour, or *Random colour per line* gives each line its own bright colour. API: `karaokeStyle` (0-2), `karaokeColor` (`#RRGGBB`), `karaokeRandom` (0-1) on `/display`.
- **Message**: type your own text and press *Show message*; it replaces the song name (in the chosen layout, or a band if the layout is Off) until you press *Clear*. Each line break starts a new line, up to `MATRIX_TEXT_MAX_LINES` (4). It is saved on the board, so it survives restarts. API: `POST /display` with `message=<text>` (empty clears).
- The page has tabs: **Playing** (speed, lip), **Text**, **Idle**, **Message**, **Wi-Fi** and **Panel**. On **Idle**, pick what shows when nothing is playing: an empty record, a fish tank, an orange glow, your own picture (uploaded from the page, resized in the browser and saved on the board; *Clear saved picture* deletes it), a Hanukkiah (choose the night), a blank screen, or 70s-palette scenes (lava blob, plasma, spiral, rings, stripes) that cross-fade into each other (`MATRIX_IDLE_*` in `.env`).
- **Moving to another Wi-Fi without a PC**: the board joins any saved network in range (the `.env` one plus up to five added on the **Wi-Fi** tab). If none is in range at boot, it opens its own Wi-Fi, `Spotify-Matrix-Setup`, and shows its password on the panel; join it from a phone, the setup page opens, pick the new network and enter its password. The setup Wi-Fi closes once the board is online.
- `MATRIX_TEST_PATTERN=1` shows moving colour stripes with a white border, for checking wiring.
- If the image is doubled or shows as half-height bands, check `MATRIX_PIN_E`. If the panel stays dark with correct wiring, try `MATRIX_DRIVER_FM6126A=1`.
- Power the panel from its own 5 V supply (4 A or more). USB cannot drive it. Disconnect power before plugging or unplugging the HUB75 ribbon.

## Raspberry Pi setup (Python runtime)

Install the RGB matrix Python bindings from the `hzeller/rpi-rgb-led-matrix` project for your HAT/wiring, then install this project's dependencies:

```bash
python3 -m venv .venv --system-site-packages
source .venv/bin/activate
pip install -r requirements.txt
```

The `--system-site-packages` flag is useful if the `rgbmatrix` bindings were installed system-wide.

This install sometimes crashes the raspberry pi zero, I had to do some fancy workarounds. Might be easier to use a pi with more memory!

## Spotify setup

In the Spotify developer dashboard, make sure this redirect URI is allowlisted exactly:

```text
http://127.0.0.1:8888/callback
```

For a headless Pi, forward the callback port from your computer:

```bash
ssh -L 8888:127.0.0.1:8888 pi@raspberrypi.local
```

Then run the script on the Pi and open the printed authorization URL in your local browser.

### Second account (ESP32)

The board can follow a second Spotify account. It shows the second account only while the first isn't playing; when both play, the first wins. While the first plays, the second isn't polled at all, so the request rate stays the same.

1. In the developer dashboard, add the person under **User Management** (apps in development mode only work for listed users).
2. Get their refresh token into its own cache file, signing in as them in a private browser window:

   ```bash
   python spotify_matrix.py --auth-only --no-browser --token-cache .cache/spotify_token_2.json
   ```

3. Optionally name the accounts in `.env` (`SPOTIFY_ACCOUNT_NAME`, `SPOTIFY_ACCOUNT_NAME_2`); the preview page shows who is playing. Then re-flash. `tools/firmware.py` reads `.cache/spotify_token_2.json`, or `SPOTIFY_REFRESH_TOKEN_2` from `.env`.

## Run

This is the working command to run the script on your raspberry pi:

```bash
sudo -E .venv/bin/python spotify_matrix.py \
  --rows 64 \
  --cols 64 \
  --chain-length 1 \
  --parallel 1 \
  --gpio-slowdown 4 \
  --no-hardware-pulse \
  --hardware-mapping adafruit-hat
```

Useful hardware options:

```bash
sudo -E .venv/bin/python spotify_matrix.py \
  --hardware-mapping regular \
  --gpio-slowdown 2 \
  --brightness 65
```

For a non-Pi test that writes one PNG frame instead of using matrix hardware:

```bash
python spotify_matrix.py --mock-output /tmp/spotify-matrix-frame.png --once
```

To verify the album art is what spins on the disk, render four local preview frames:

```bash
python spotify_matrix.py --preview-frames /tmp/spotify-matrix-preview
```
