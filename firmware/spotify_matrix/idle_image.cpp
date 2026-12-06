#include "idle_image.h"

#include <LittleFS.h>

#include "log.h"

namespace {

constexpr const char* kPath = "/idle_image.rgb";

}  // namespace

void IdleImage::begin() {
  // Formats the data partition on first use (takes a few seconds once).
  if (!LittleFS.begin(true)) {
    LOG("image: file system unavailable, uploads will not be kept");
    return;
  }
  File file = LittleFS.open(kPath, "r");
  if (!file) return;
  if (file.size() == Frame::kBytes) {
    auto* image = new Frame();
    if (file.read(image->rgb, Frame::kBytes) == Frame::kBytes) {
      std::lock_guard<std::mutex> lock(mutex_);
      image_ = image;
      LOG("image: loaded saved idle picture");
    } else {
      delete image;
    }
  }
  file.close();
}

bool IdleImage::has() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return image_ != nullptr;
}

bool IdleImage::draw(Frame& out) const {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!image_) return false;
  memcpy(out.rgb, image_->rgb, Frame::kBytes);
  return true;
}

bool IdleImage::save(const uint8_t* rgb) {
  auto* image = new Frame();
  memcpy(image->rgb, rgb, Frame::kBytes);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    delete image_;
    image_ = image;
  }
  File file = LittleFS.open(kPath, "w");
  const bool ok = file && file.write(rgb, Frame::kBytes) == Frame::kBytes;
  file.close();
  LOG("image: new idle picture%s", ok ? " saved" : " (shown, but saving to flash failed)");
  return ok;
}

void IdleImage::clear() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    delete image_;
    image_ = nullptr;
  }
  LittleFS.remove(kPath);
  LOG("image: idle picture removed");
}
