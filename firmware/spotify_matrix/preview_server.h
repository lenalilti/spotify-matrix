#pragma once

#include <WebServer.h>

#include "frame.h"
#include "playback_state.h"

// Small web UI on port 80 that mirrors the panel in a browser:
//   /        live preview page
//   /frame   raw RGB888 bytes of the latest frame
//   /status  JSON with track info and device health
class PreviewServer {
 public:
  PreviewServer(const Frame& frame, const PlaybackState& state) : frame_(frame), state_(state) {}

  void begin();
  void handle();  // call from loop()

 private:
  void sendStatus();

  const Frame& frame_;
  const PlaybackState& state_;
  WebServer server_{80};
  bool started_ = false;
};
