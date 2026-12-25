#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>
#include <cassert>
#include <mutex>

// A real lock that counts every call, so tests can see what font code asks for.
struct CountedMutex {
  std::mutex mutex;
  std::atomic<void*> holder{nullptr};
};
inline std::atomic<int> lockCalls{0};

inline void* xSemaphoreGetMutexHolder(void* semaphore) {
  ++lockCalls;
  return static_cast<CountedMutex*>(semaphore)->holder.load();
}
inline int xSemaphoreTake(void* semaphore, int) {
  ++lockCalls;
  auto* lock = static_cast<CountedMutex*>(semaphore);
  assert(lock->holder.load() != xTaskGetCurrentTaskHandle());  // FreeRTOS would wait forever
  lock->mutex.lock();
  lock->holder = xTaskGetCurrentTaskHandle();
  return pdTRUE;
}
inline void xSemaphoreGive(void* semaphore) {
  ++lockCalls;
  auto* lock = static_cast<CountedMutex*>(semaphore);
  assert(lock->holder.load() == xTaskGetCurrentTaskHandle());
  lock->holder = nullptr;
  lock->mutex.unlock();
}
