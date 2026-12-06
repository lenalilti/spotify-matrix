#pragma once

#include <HTTPUpdateServer.h>
#include <WebServer.h>

#include <atomic>
#include <mutex>

#include "frame.h"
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
//   /restart   POST: reboot the board
//   /update    firmware upload over Wi-Fi, if MATRIX_OTA_PASSWORD is set
// Runs in its own task on core 0 so slow clients never stall rendering.
class PreviewServer {
 public:
  PreviewServer(const PlaybackState& state, RuntimeSettings& settings)
      : state_(state), settings_(settings) {}

  void begin();
  // Called by the render loop after each frame; cheap copy under a lock.
  void publish(const Frame& frame, uint32_t renderMicros, uint32_t showMicros);

 private:
  static void taskEntry(void* self);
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

  const PlaybackState& state_;
  RuntimeSettings& settings_;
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
};
