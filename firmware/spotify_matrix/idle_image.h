#pragma once

#include <mutex>

#include "frame.h"

// A user-uploaded picture for the idle screen: raw RGB888 at the frame size,
// stored in flash (LittleFS) so it survives restarts. Thread-safe: the web
// server saves while the render loop draws.
class IdleImage {
 public:
  void begin();
  bool has() const;
  // Copies the picture into out; returns false (out untouched) if there is none.
  bool draw(Frame& out) const;
  // rgb must hold Frame::kBytes bytes. Returns false if writing to flash failed.
  bool save(const uint8_t* rgb);
  void clear();

 private:
  mutable std::mutex mutex_;
  Frame* image_ = nullptr;  // PSRAM; null when there is no picture
};
