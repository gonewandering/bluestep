#include "config_store.h"

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace config {

namespace {
const char* TAG = "config";
const char* kNamespace = "btstep";
}  // namespace

void load(settings::Settings& s) {
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    ESP_LOGW(TAG, "NVS layout changed: erasing");
    nvs_flash_erase();
    err = nvs_flash_init();
  }
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "NVS unavailable (%s): using default settings", esp_err_to_name(err));
    return;
  }
  nvs_handle_t h;
  if (nvs_open(kNamespace, NVS_READONLY, &h) != ESP_OK) return;  // nothing stored yet
  size_t n = 0;
  const settings::Key* keys = settings::keys(&n);
  for (size_t i = 0; i < n; ++i) {
    int32_t v = 0;
    if (nvs_get_i32(h, keys[i].name, &v) != ESP_OK) continue;
    if (settings::set(s, keys[i].name, v) != settings::SetResult::Ok)
      ESP_LOGW(TAG, "stored %s=%ld is out of range: default kept", keys[i].name, static_cast<long>(v));
  }
  nvs_close(h);
}

bool save(const settings::Settings& s, const char* key) {
  int32_t v = 0;
  if (!settings::get(s, key, &v)) return false;
  nvs_handle_t h;
  if (nvs_open(kNamespace, NVS_READWRITE, &h) != ESP_OK) return false;
  const bool ok = nvs_set_i32(h, key, v) == ESP_OK && nvs_commit(h) == ESP_OK;
  nvs_close(h);
  return ok;
}

}  // namespace config
