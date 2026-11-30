#pragma once
#include "freertos/FreeRTOS.h"
typedef void* TaskHandle_t;
// Advances the simulated board by the given number of milliseconds.
void vTaskDelay(TickType_t ticks);
inline uint32_t ulTaskNotifyTake(BaseType_t, TickType_t) { return 0; }
inline BaseType_t xTaskCreatePinnedToCore(void (*)(void*), const char*, uint32_t, void*, int,
                                          TaskHandle_t*, int) { return pdTRUE; }
