#include "frame_presenter.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <string.h>

#include "log.h"

namespace {

// The task only copies pixels into the DMA buffer, so a small stack does;
// internal RAM is scarce (TLS needs it).
constexpr uint32_t kTaskStackBytes = 4 * 1024;
// Same priority as the web server and Spotify poller, which share its core,
// so they still get time while frames are written.
constexpr UBaseType_t kTaskPriority = 1;
// The Arduino loop (rendering) runs on core 1.
constexpr BaseType_t kTaskCore = 0;

}  // namespace

bool FramePresenter::begin() {
  slot_ = static_cast<Frame*>(heap_caps_malloc(sizeof(Frame), MALLOC_CAP_SPIRAM));
  slotFree_ = xSemaphoreCreateBinary();
  slotReady_ = xSemaphoreCreateBinary();
  if (slot_ && slotFree_ && slotReady_) {
    xSemaphoreGive(slotFree_);
    if (xTaskCreatePinnedToCore(taskEntry, "presenter", kTaskStackBytes, this, kTaskPriority,
                                nullptr, kTaskCore) == pdPASS) {
      return true;
    }
  }
  LOG("presenter: no memory for the display task, showing frames inline");
  heap_caps_free(slot_);
  slot_ = nullptr;
  return false;
}

void FramePresenter::submit(const Frame& frame, uint32_t renderMicros) {
  if (!slot_) return present(frame, renderMicros);
  xSemaphoreTake(slotFree_, portMAX_DELAY);
  memcpy(slot_->rgb, frame.rgb, Frame::kBytes);
  slotRenderMicros_ = renderMicros;
  xSemaphoreGive(slotReady_);
}

void FramePresenter::taskEntry(void* self) { static_cast<FramePresenter*>(self)->run(); }

void FramePresenter::run() {
  for (;;) {
    xSemaphoreTake(slotReady_, portMAX_DELAY);
    present(*slot_, slotRenderMicros_);
    xSemaphoreGive(slotFree_);
  }
}

// Only this method touches the panel once the task runs.
void FramePresenter::present(const Frame& frame, uint32_t renderMicros) {
  matrix_.apply(settings_.panel());
  const uint32_t start = micros();
  matrix_.show(frame);
  preview_.publish(frame, renderMicros, micros() - start);
}
