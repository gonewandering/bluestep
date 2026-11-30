#include "hal.h"

#include <initializer_list>

#include "driver/gpio.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "hal/gpio_ll.h"
#include "soc/gpio_struct.h"

#include "board.h"

// ------------------------------------------------------------- reset guards
// Bridge off, driver asleep, both eFuses off, by direct register writes: usable from an
// interrupt and from the panic handler, where the flash cache may be off.
extern "C" void IRAM_ATTR btstep_pins_safe(void) {
  gpio_ll_set_level(&GPIO, board::kPinTmcDrvEnN, 1);
  gpio_ll_set_level(&GPIO, board::kPinTmcSleepN, 0);
  gpio_ll_set_level(&GPIO, board::kPinVmotEn, 0);
  gpio_ll_set_level(&GPIO, board::kPinOutEn, 0);
}

// Called by ESP-IDF from the task watchdog interrupt, before it panics.
extern "C" void IRAM_ATTR esp_task_wdt_isr_user_handler(void) { btstep_pins_safe(); }

// Linked with -Wl,--wrap=esp_panic_handler (platformio.ini): first thing in every panic.
extern "C" void __real_esp_panic_handler(void* info);
extern "C" void IRAM_ATTR __wrap_esp_panic_handler(void* info) {
  btstep_pins_safe();
  __real_esp_panic_handler(info);
}

namespace hal {

namespace {

const char* TAG = "hal";

constexpr uint64_t bit(int pin) { return 1ULL << pin; }

void outputAt(int pin, int level) {
  // Level first, then direction: the pin never drives the wrong level.
  gpio_set_level(static_cast<gpio_num_t>(pin), level);
  gpio_config_t c = {};
  c.pin_bit_mask = bit(pin);
  c.mode = GPIO_MODE_OUTPUT;
  c.pull_up_en = GPIO_PULLUP_DISABLE;
  c.pull_down_en = GPIO_PULLDOWN_DISABLE;
  c.intr_type = GPIO_INTR_DISABLE;
  gpio_config(&c);
  gpio_set_level(static_cast<gpio_num_t>(pin), level);
}

void inputs(uint64_t mask, bool pull_up) {
  gpio_config_t c = {};
  c.pin_bit_mask = mask;
  c.mode = GPIO_MODE_INPUT;
  c.pull_up_en = pull_up ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
  c.pull_down_en = GPIO_PULLDOWN_DISABLE;
  c.intr_type = GPIO_INTR_DISABLE;
  gpio_config(&c);
}

bool low(int pin) { return gpio_get_level(static_cast<gpio_num_t>(pin)) == 0; }

adc_oneshot_unit_handle_t s_adc = nullptr;
adc_cali_handle_t s_cali = nullptr;
TaskHandle_t s_wake_task = nullptr;

void IRAM_ATTR faultLineIsr(void*) {
  BaseType_t woken = pdFALSE;
  if (s_wake_task) vTaskNotifyGiveFromISR(s_wake_task, &woken);
  if (woken) portYIELD_FROM_ISR();
}

}  // namespace

void initSafe() {
  // The OUT port first: GPIO39 is the one enable line with a reset pull-up.
  outputAt(board::kPinOutEn, 0);
  outputAt(board::kPinVmotEn, 0);
  outputAt(board::kPinTmcSleepN, 0);
  outputAt(board::kPinTmcDrvEnN, 1);
  outputAt(board::kPinTmcCsN, 1);
  outputAt(board::kPinEncCsN, 1);
  outputAt(board::kPinLedR, 1);  // LED is active low
  outputAt(board::kPinLedG, 1);
  outputAt(board::kPinLedB, 1);

  // Open-drain lines without a resistor on the board (design review rule 5).
  uint64_t od = 0;
  for (int pin : board::kOpenDrainInputs) od |= bit(pin);
  inputs(od, true);
  // BOOT button to ground; encoder data (so a missing encoder reads as all ones).
  inputs(bit(board::kPinBtnBoot) | bit(board::kPinEncDo), true);
  // AUX has its own 10k pull-up (R24) and is shared with the TMC5240 REFL pin: input only.
  inputs(bit(board::kPinAuxIn), false);
}

bool initAdc() {
  adc_oneshot_unit_init_cfg_t unit = {};
  unit.unit_id = ADC_UNIT_1;
  if (adc_oneshot_new_unit(&unit, &s_adc) != ESP_OK) {
    ESP_LOGE(TAG, "ADC1 init failed");
    s_adc = nullptr;
    return false;
  }
  adc_oneshot_chan_cfg_t ch = {};
  ch.atten = ADC_ATTEN_DB_12;       // 0 to about 3.1 V; 21 V on a rail is 1.91 V at the pin
  ch.bitwidth = ADC_BITWIDTH_DEFAULT;
  for (int c : {board::kAdcChVbus, board::kAdcChVmot, board::kAdcChOutCc1, board::kAdcChOutCc2}) {
    if (adc_oneshot_config_channel(s_adc, static_cast<adc_channel_t>(c), &ch) != ESP_OK) {
      ESP_LOGE(TAG, "ADC channel %d config failed", c);
      return false;
    }
  }
  adc_cali_curve_fitting_config_t cal = {};
  cal.unit_id = ADC_UNIT_1;
  cal.chan = static_cast<adc_channel_t>(board::kAdcChVbus);
  cal.atten = ADC_ATTEN_DB_12;
  cal.bitwidth = ADC_BITWIDTH_DEFAULT;
  if (adc_cali_create_scheme_curve_fitting(&cal, &s_cali) != ESP_OK) {
    ESP_LOGW(TAG, "no ADC calibration data: using the nominal scale");
    s_cali = nullptr;
  }
  return true;
}

int32_t adcPin_mV(int channel, int samples) {
  if (!s_adc || samples < 1) return 0;
  int32_t sum = 0;
  int n = 0;
  for (int i = 0; i < samples; ++i) {
    int raw = 0;
    if (adc_oneshot_read(s_adc, static_cast<adc_channel_t>(channel), &raw) != ESP_OK) continue;
    int mv = 0;
    if (s_cali && adc_cali_raw_to_voltage(s_cali, raw, &mv) == ESP_OK) sum += mv;
    else sum += raw * 3100 / 4095;
    ++n;
  }
  return n ? sum / n : 0;
}

void setVmotEn(bool on)  { gpio_set_level(static_cast<gpio_num_t>(board::kPinVmotEn), on); }
void setOutEn(bool on)   { gpio_set_level(static_cast<gpio_num_t>(board::kPinOutEn), on); }
void setSleepN(bool on)  { gpio_set_level(static_cast<gpio_num_t>(board::kPinTmcSleepN), on); }
void setBridge(bool on)  { gpio_set_level(static_cast<gpio_num_t>(board::kPinTmcDrvEnN), !on); }

void setLed(led::Color c) {
  const uint8_t v = static_cast<uint8_t>(c);
  gpio_set_level(static_cast<gpio_num_t>(board::kPinLedR), !(v & 1));
  gpio_set_level(static_cast<gpio_num_t>(board::kPinLedG), !(v & 2));
  gpio_set_level(static_cast<gpio_num_t>(board::kPinLedB), !(v & 4));
}

bool vmotFault()     { return low(board::kPinVmotFltN); }
bool outFault()      { return low(board::kPinOutFltN); }
bool pdGood()        { return low(board::kPinPdPgN); }
bool diag0Low()      { return low(board::kPinTmcDiag0); }
bool diag1Low()      { return low(board::kPinTmcDiag1); }
int  ovLevel()       { return gpio_get_level(static_cast<gpio_num_t>(board::kPinTmcOv)); }
bool auxHigh()       { return !low(board::kPinAuxIn); }
bool buttonPressed() { return low(board::kPinBtnBoot); }

void installResetGuards() {
  if (esp_register_shutdown_handler(btstep_pins_safe) != ESP_OK)
    ESP_LOGW(TAG, "restart hook not installed");
}

void wakeOnFaultLines(TaskHandle_t task) {
  s_wake_task = task;
  if (gpio_install_isr_service(0) != ESP_OK) {
    ESP_LOGW(TAG, "GPIO ISR service unavailable: fault lines are polled only");
    return;
  }
  for (int pin : {board::kPinTmcOv, board::kPinTmcDiag0, board::kPinVmotFltN, board::kPinOutFltN}) {
    const gpio_num_t g = static_cast<gpio_num_t>(pin);
    gpio_set_intr_type(g, GPIO_INTR_ANYEDGE);
    gpio_isr_handler_add(g, faultLineIsr, nullptr);
  }
}

uint32_t millis() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

}  // namespace hal
