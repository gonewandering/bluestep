#pragma once
#include "freertos/FreeRTOS.h"
typedef void* SemaphoreHandle_t;
struct StaticSemaphore_t { int unused; };
inline SemaphoreHandle_t xSemaphoreCreateBinaryStatic(StaticSemaphore_t* s) { return s; }
inline BaseType_t xSemaphoreGive(SemaphoreHandle_t) { return pdTRUE; }
inline BaseType_t xSemaphoreTake(SemaphoreHandle_t, TickType_t) { return pdTRUE; }
inline void vSemaphoreDelete(SemaphoreHandle_t) {}
