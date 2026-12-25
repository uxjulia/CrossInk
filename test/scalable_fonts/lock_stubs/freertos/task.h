#pragma once
inline void* xTaskGetCurrentTaskHandle() {
  thread_local char task;
  return &task;
}
