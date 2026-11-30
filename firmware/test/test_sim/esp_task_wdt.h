// Host stand-in for esp_task_wdt.h (test_sim only).
#pragma once
inline int esp_task_wdt_add(void*) { return 0; }
inline int esp_task_wdt_reset() { return 0; }
