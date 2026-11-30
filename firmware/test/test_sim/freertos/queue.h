#pragma once
#include "freertos/FreeRTOS.h"
typedef void* QueueHandle_t;
inline QueueHandle_t xQueueCreate(uint32_t, uint32_t) { return nullptr; }
inline BaseType_t xQueueReceive(QueueHandle_t, void*, TickType_t) { return pdFALSE; }
inline BaseType_t xQueueSend(QueueHandle_t, const void*, TickType_t) { return pdTRUE; }
