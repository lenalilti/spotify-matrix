#pragma once

#include <Arduino.h>

#include <memory>
#include <vector>

// Decoded album art in RGB888. Large buffers land in PSRAM automatically.
struct ArtImage {
  int width = 0;
  int height = 0;
  std::vector<uint8_t> rgb;
};

using ArtImagePtr = std::shared_ptr<const ArtImage>;

// Downloads a JPEG over HTTPS and decodes it, downscaling (1/2, 1/4, 1/8)
// while keeping both edges >= minEdge. Returns nullptr on failure.
ArtImagePtr loadAlbumArt(const String& url, int minEdge);
