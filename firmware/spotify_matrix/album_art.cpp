#include "album_art.h"

#include <HTTPClient.h>
#include <JPEGDEC.h>
#include <NetworkClientSecure.h>

#include "config.h"
#include "log.h"

namespace {

constexpr uint32_t kHttpTimeoutMs = 15000;

bool download(const String& url, std::vector<uint8_t>& out) {
  NetworkClientSecure tls;
  tls.useBuiltinCACertBundle();
  HTTPClient http;
  http.setTimeout(kHttpTimeoutMs);
  if (!http.begin(tls, url)) {
    LOG("art: cannot open %s", url.c_str());
    return false;
  }

  const int status = http.GET();
  if (status != HTTP_CODE_OK) {
    char tlsError[96] = "";
    tls.lastError(tlsError, sizeof(tlsError));
    LOG("art: HTTP %d (%s) tls: %s, free internal heap %u", status,
        HTTPClient::errorToString(status).c_str(), tlsError, (unsigned)ESP.getFreeHeap());
    http.end();
    return false;
  }

  const int length = http.getSize();  // -1 when the server streams
  if (length > MATRIX_ART_MAX_BYTES) {
    LOG("art: %d bytes exceeds MATRIX_ART_MAX_BYTES", length);
    http.end();
    return false;
  }

  out.clear();
  out.reserve(length > 0 ? length : 64 * 1024);
  NetworkClient* stream = http.getStreamPtr();
  uint8_t chunk[1024];
  const uint32_t deadline = millis() + kHttpTimeoutMs;

  while (http.connected() && (length < 0 || (int)out.size() < length)) {
    if (millis() > deadline) {
      LOG("art: download timed out");
      break;
    }
    const size_t available = stream->available();
    if (!available) {
      delay(1);
      continue;
    }
    const int n = stream->readBytes(chunk, min(available, sizeof(chunk)));
    out.insert(out.end(), chunk, chunk + n);
    if (out.size() > MATRIX_ART_MAX_BYTES) {
      LOG("art: stream exceeds MATRIX_ART_MAX_BYTES");
      break;
    }
  }
  http.end();

  const bool complete = length < 0 ? !out.empty() : (int)out.size() == length;
  if (!complete) LOG("art: incomplete download (%u of %d bytes)", (unsigned)out.size(), length);
  return complete;
}

int drawBlock(JPEGDRAW* draw) {
  auto* image = static_cast<ArtImage*>(draw->pUser);
  for (int row = 0; row < draw->iHeight; ++row) {
    const int y = draw->y + row;
    if (y >= image->height) break;
    for (int col = 0; col < draw->iWidthUsed; ++col) {
      const int x = draw->x + col;
      if (x >= image->width) break;
      const uint16_t px = draw->pPixels[row * draw->iWidth + col];
      uint8_t* dst = &image->rgb[(y * image->width + x) * 3];
      // Expand RGB565 to RGB888, replicating high bits into the low ones.
      const uint8_t r5 = px >> 11, g6 = (px >> 5) & 0x3F, b5 = px & 0x1F;
      dst[0] = (r5 << 3) | (r5 >> 2);
      dst[1] = (g6 << 2) | (g6 >> 4);
      dst[2] = (b5 << 3) | (b5 >> 2);
    }
  }
  return 1;
}

// Largest JPEGDEC scale that keeps the short edge >= minEdge.
int pickScale(int width, int height, int minEdge, int& divisor) {
  const int shortEdge = min(width, height);
  const struct { int divisor; int flag; } options[] = {
      {8, JPEG_SCALE_EIGHTH}, {4, JPEG_SCALE_QUARTER}, {2, JPEG_SCALE_HALF}};
  for (const auto& option : options) {
    if (shortEdge / option.divisor >= minEdge) {
      divisor = option.divisor;
      return option.flag;
    }
  }
  divisor = 1;
  return 0;
}

}  // namespace

ArtImagePtr loadAlbumArt(const String& url, int minEdge) {
  std::vector<uint8_t> jpegBytes;
  if (!download(url, jpegBytes)) return nullptr;

  // JPEGDEC holds ~17 KB of state; keep it off the task stack.
  static JPEGDEC jpeg;
  if (!jpeg.openRAM(jpegBytes.data(), jpegBytes.size(), drawBlock)) {
    LOG("art: JPEG open failed (error %d)", jpeg.getLastError());
    return nullptr;
  }

  int divisor = 1;
  const int scaleFlag = pickScale(jpeg.getWidth(), jpeg.getHeight(), minEdge, divisor);

  auto image = std::make_shared<ArtImage>();
  image->width = (jpeg.getWidth() + divisor - 1) / divisor;
  image->height = (jpeg.getHeight() + divisor - 1) / divisor;
  image->rgb.assign(image->width * image->height * 3, 0);

  jpeg.setPixelType(RGB565_LITTLE_ENDIAN);
  jpeg.setUserPointer(image.get());
  const bool ok = jpeg.decode(0, 0, scaleFlag);
  jpeg.close();

  if (!ok) {
    LOG("art: JPEG decode failed (error %d)", jpeg.getLastError());
    return nullptr;
  }
  LOG("art: decoded %dx%d (1/%d of %d bytes JPEG)", image->width, image->height, divisor,
      (int)jpegBytes.size());
  return image;
}
