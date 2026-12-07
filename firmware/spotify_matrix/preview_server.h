#pragma once

#include <HTTPUpdateServer.h>
#include <WebServer.h>

#include <atomic>
#include <functional>
#include <mutex>

#include "frame.h"
#include "idle_image.h"
#include "wifi_link.h"
#include "playback_state.h"
#include "runtime_settings.h"

// Small web UI on port 80 that mirrors the panel in a browser:
//   /          live preview page
//   /frame     raw RGB888 bytes of the latest frame
//   /status    JSON with track info and device health
//   /settings  GET current settings, POST rpm=<value> to change spin speed
//   /panel     GET panel tuning, POST fields to change it (may reboot)
//   /panel/reset  POST: restore panel defaults (may reboot)
//   /display   GET record look (lip, song name), POST fields to change it
//   /image     POST a raw RGB888 frame-sized picture for the idle screen
//   /image/clear  POST: remove it
//   /wifi      GET status and saved networks; /wifi/scan GET nearby networks
//   /wifi/save, /wifi/forget  POST ssid (+ password) to add or remove one
//   /restart   POST: reboot the board
//   /update    firmware upload over Wi-Fi, if MATRIX_OTA_PASSWORD is set
// Runs in its own task on core 0 so slow clients never stall rendering.
class PreviewServer {
 public:
  PreviewServer(const PlaybackState& state, RuntimeSettings& settings, IdleImage& image,
                WifiLink& wifi)
      : state_(state), settings_(settings), image_(image), wifi_(wifi) {}

  void begin();
  // Called by the render loop after each frame; cheap copy under a lock.
  void publish(const Frame& frame, uint32_t renderMicros, uint32_t showMicros);

 private:
  static void taskEntry(void* self);
  bool addressedToUs();
  bool sameOrigin();
  // Registers a POST route that refuses cross-site requests.
  void onGet(const char* path, std::function<void()> handler);
  void onPost(const char* path, std::function<void()> handler);
  void sendFrame();
  void sendStatus();
  void sendSettings();
  void updateSettings();
  void sendPanel();
  void updatePanel();
  void resetPanel();
  void sendPanelResult(bool rebooting);
  void sendDisplay(const DisplayConfig& d);
  void updateDisplay();
  void receiveImageChunk();
  void finishImageUpload();
  void sendWifi();
  void sendWifiScan();
  void redirectToSetup();

  const PlaybackState& state_;
  RuntimeSettings& settings_;
  IdleImage& image_;
  WifiLink& wifi_;
  WebServer server_{80};
  HTTPUpdateServer updater_;
  std::atomic<bool> rebootRequested_{false};
  bool started_ = false;

  std::mutex frameMutex_;
  // In PSRAM: internal RAM is reserved for TLS buffers.
  Frame* latest_ = nullptr;      // written by the render loop
  Frame* sendBuffer_ = nullptr;  // read by the server task, outside the lock
  std::atomic<uint32_t> renderMicros_{0};
  std::atomic<uint32_t> showMicros_{0};
  std::atomic<uint32_t> frameCount_{0};
  // Upload in progress (server task only).
  Frame* upload_ = nullptr;
  size_t uploadBytes_ = 0;
};
