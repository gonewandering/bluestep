// Host stand-in for FreeRTOS (test_sim only): just enough for src/controller.cpp and
// src/motion.cpp to compile. Nothing here schedules anything.
#pragma once
#include <cstdint>
typedef int BaseType_t;
typedef uint32_t TickType_t;
#define pdTRUE 1
#define pdFALSE 0
#define portMAX_DELAY 0xFFFFFFFFu
#define pdMS_TO_TICKS(ms) (static_cast<TickType_t>(ms))
