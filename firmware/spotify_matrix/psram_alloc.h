#pragma once

#include <esp_heap_caps.h>

#include <cstdlib>
#include <vector>

// Allocator that puts container storage in PSRAM, keeping the scarce internal
// RAM free for TLS handshakes and Wi-Fi. Falls back to the normal heap when
// PSRAM is full or missing.
template <typename T>
struct PsramAllocator {
  using value_type = T;

  PsramAllocator() = default;
  template <typename U>
  PsramAllocator(const PsramAllocator<U>&) {}

  T* allocate(size_t n) {
    void* p = heap_caps_malloc(n * sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = malloc(n * sizeof(T));
    if (!p) abort();  // exceptions are off; out of memory is fatal either way
    return static_cast<T*>(p);
  }
  void deallocate(T* p, size_t) { heap_caps_free(p); }

  template <typename U>
  bool operator==(const PsramAllocator<U>&) const { return true; }
  template <typename U>
  bool operator!=(const PsramAllocator<U>&) const { return false; }
};

template <typename T>
using PsramVector = std::vector<T, PsramAllocator<T>>;
