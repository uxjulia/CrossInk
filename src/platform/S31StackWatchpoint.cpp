#if FREEINK_DEVICE_METALIO_EINK4_PLUS && !defined(SIMULATOR)
#include <esp_attr.h>
#include <sdkconfig.h>

// Adapted from Tcenova's CrossPoint #4938. The prebuilt S31 core arms a store
// watchpoint at every task switch, slowing ordinary code while it remains armed.
// Keep the hardware stack guard, FreeRTOS canary and compiler checks. Only the
// trap at the offending store is lost. Revisit when updating the Arduino core.
#if !CONFIG_IDF_TARGET_ESP32S31 || !CONFIG_ESP_SYSTEM_HW_STACK_GUARD || !CONFIG_FREERTOS_CHECK_STACKOVERFLOW_CANARY || \
    !CONFIG_COMPILER_STACK_CHECK
#error "Recheck stack protection before disabling the S31 stack watchpoint"
#endif
extern "C" void IRAM_ATTR __wrap_vPortSetStackWatchpoint(void*) {}
#endif
