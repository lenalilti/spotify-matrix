#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "frame.h"
#include "matrix_output.h"
#include "preview_server.h"
#include "runtime_settings.h"

// Writes frames to the panel from its own task on the other core, so the next
// frame is rendered while the current one is shown. One frame is in flight at
// a time: submit() waits while the panel is still busy with the previous one.
class FramePresenter {
 public:
  FramePresenter(MatrixOutput& matrix, RuntimeSettings& settings, PreviewServer& preview)
      : matrix_(matrix), settings_(settings), preview_(preview) {}

  // Starts the task. Without memory for it, submit() shows frames inline.
  bool begin();
  // Copies the frame for display. Call from one task only.
  void submit(const Frame& frame, uint32_t renderMicros);

 private:
  static void taskEntry(void* self);
  void run();
  void present(const Frame& frame, uint32_t renderMicros);

  MatrixOutput& matrix_;
  RuntimeSettings& settings_;
  PreviewServer& preview_;
  Frame* slot_ = nullptr;  // the frame being handed over or shown
  uint32_t slotRenderMicros_ = 0;
  SemaphoreHandle_t slotFree_ = nullptr;
  SemaphoreHandle_t slotReady_ = nullptr;
};
