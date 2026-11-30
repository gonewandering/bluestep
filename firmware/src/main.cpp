// BT-Step firmware entry point. See ../README.md.
#include <cstdio>

#include "esp_log.h"
#include "esp_mac.h"

#include "config_store.h"
#include "controller.h"
#include "drivers.h"
#include "hal.h"
#include "settings.h"
#include "transport_ble.h"
#include "usb_console.h"
#include "version.h"
#include "wifi.h"

namespace {
const char* TAG = "main";

void bleLine(const char* line, char* reply, size_t reply_size) {
  controller::execute(line, reply, reply_size);
}
}  // namespace

extern "C" void app_main(void) {
  // Before anything else: both eFuses off, driver asleep, bridge off (design review rule 1).
  hal::initSafe();
  hal::installResetGuards();

  ESP_LOGI(TAG, "BT-Step firmware %s", BTSTEP_FW_VERSION);

  static settings::Settings settings;
  config::load(settings);  // also brings up NVS, which BLE and Wi-Fi need

  // A failed init leaves that part reading "nothing there": supply voltage 0, no PD chip,
  // no driver, no encoder. Each of those keeps the motor rail and the OUT port off.
  hal::initAdc();
  pd::init();
  tmc::init();
  enc::init();

  controller::start(settings);

  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_BT);
  static char name[20];
  snprintf(name, sizeof(name), "BT-Step-%02X%02X", mac[4], mac[5]);

  ble_transport_start(name, bleLine, controller::kReplySize);
  wifi::start(name);
  usbconsole::start();
}
