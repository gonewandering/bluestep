// Host stand-in for ESP-IDF's esp_log.h, used only by test_sim.
// The arguments are still type-checked against the format string.
#pragma once
#include <cstdio>
#define BTSTEP_SIM_LOG(tag, fmt, ...) \
  do { (void)(tag); if (false) std::printf(fmt, ##__VA_ARGS__); } while (0)
#define ESP_LOGE(tag, fmt, ...) BTSTEP_SIM_LOG(tag, fmt, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...) BTSTEP_SIM_LOG(tag, fmt, ##__VA_ARGS__)
#define ESP_LOGI(tag, fmt, ...) BTSTEP_SIM_LOG(tag, fmt, ##__VA_ARGS__)
#define ESP_LOGD(tag, fmt, ...) BTSTEP_SIM_LOG(tag, fmt, ##__VA_ARGS__)
