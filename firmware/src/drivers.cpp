#include "drivers.h"

#include <cstring>
#include <initializer_list>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "esp_log.h"

#include "board.h"
#include "tmc5240.h"

// ------------------------------------------------------------------ CH224Q
namespace pd {

namespace {
const char* TAG = "pd";
i2c_master_bus_handle_t s_bus = nullptr;
i2c_master_dev_handle_t s_dev = nullptr;
uint8_t s_addr = 0;
bool s_had_contract = false;
constexpr int kTimeout_ms = 20;

bool readReg(uint8_t reg, uint8_t* buf, size_t len) {
  return s_dev && i2c_master_transmit_receive(s_dev, &reg, 1, buf, len, kTimeout_ms) == ESP_OK;
}

bool attach() {
  if (s_dev) return true;
  if (!s_bus) return false;
  for (uint8_t addr : {board::kCh224qAddr, board::kCh224qAddrAlt}) {
    if (i2c_master_probe(s_bus, addr, kTimeout_ms) != ESP_OK) continue;
    i2c_device_config_t dev = {};
    dev.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev.device_address = addr;
    dev.scl_speed_hz = board::kI2cHz;
    if (i2c_master_bus_add_device(s_bus, &dev, &s_dev) == ESP_OK) {
      s_addr = addr;
      ESP_LOGI(TAG, "CH224Q at 0x%02X", addr);
      return true;
    }
    s_dev = nullptr;
  }
  return false;
}
}  // namespace

bool init() {
  i2c_master_bus_config_t bus = {};
  bus.i2c_port = I2C_NUM_0;
  bus.sda_io_num = static_cast<gpio_num_t>(board::kPinI2cSda);
  bus.scl_io_num = static_cast<gpio_num_t>(board::kPinI2cScl);
  bus.clk_source = I2C_CLK_SRC_DEFAULT;
  bus.glitch_ignore_cnt = 7;
  // The only pull-ups are the ~10k ones inside the CH224Q; the ESP32's help a little.
  bus.flags.enable_internal_pullup = true;
  if (i2c_new_master_bus(&bus, &s_bus) != ESP_OK) {
    ESP_LOGE(TAG, "I2C bus init failed");
    s_bus = nullptr;
    return false;
  }
  if (!attach()) ESP_LOGW(TAG, "CH224Q not found at 0x22 or 0x23");
  return true;
}

bool poll(Info& info) {
  if (!attach()) {
    info = Info();
    return false;
  }
  uint8_t st = 0, cur = 0;
  if (!readReg(ch224q::kRegStatus, &st, 1)) {
    info.present = false;
    info.contract = false;
    s_had_contract = false;  // read the capabilities again when it answers
    return false;
  }
  info.present = true;
  info.addr = s_addr;
  info.raw_status = st;
  info.status = ch224q::decodeStatus(st);
  info.contract = info.status.pd;
  info.source_mA = 0;
  if (info.contract && readReg(ch224q::kRegCurrent, &cur, 1))
    info.source_mA = ch224q::decodeCurrent_mA(cur);

  if (info.contract && !s_had_contract) {
    uint8_t caps[ch224q::kSrcCapLen] = {0};
    info.npdo = 0;
    info.contract_mV = 0;
    if (readReg(ch224q::kRegSrcCap, caps, sizeof(caps))) {
      info.npdo = ch224q::decodeSourceCaps(caps, sizeof(caps), info.pdo, 7);
      info.contract_mV = ch224q::contractVoltage_mV(info.pdo, info.npdo, 20000, nullptr);
      ESP_LOG_BUFFER_HEX_LEVEL(TAG, caps, sizeof(caps), ESP_LOG_DEBUG);
    }
    ESP_LOGI(TAG, "PD contract: %ld mA available, %d source levels decoded",
             static_cast<long>(info.source_mA), info.npdo);
  } else if (!info.contract) {
    info.npdo = 0;
    info.contract_mV = 0;
  }
  s_had_contract = info.contract;
  return true;
}

}  // namespace pd

// ----------------------------------------------------------------- TMC5240
namespace tmc {

namespace {
const char* TAG = "tmc";
spi_device_handle_t s_dev = nullptr;

tmc5240::Reply xfer(const tmc5240::Datagram& d) {
  uint8_t rx[5] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  if (s_dev) {
    spi_transaction_t t = {};
    t.length = 40;
    t.tx_buffer = d.b;
    t.rx_buffer = rx;
    spi_device_polling_transmit(s_dev, &t);
  }
  return tmc5240::decodeReply(rx);
}
}  // namespace

bool init() {
  spi_bus_config_t bus = {};
  bus.mosi_io_num = board::kPinTmcMosi;
  bus.miso_io_num = board::kPinTmcMiso;
  bus.sclk_io_num = board::kPinTmcSck;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = 8;
  if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_DISABLED) != ESP_OK) {
    ESP_LOGE(TAG, "SPI2 init failed");
    return false;
  }
  spi_device_interface_config_t dev = {};
  dev.mode = 3;                       // CPOL 1, CPHA 1
  dev.clock_speed_hz = 1000000;       // routed through the GPIO matrix; far below the limit
  dev.spics_io_num = board::kPinTmcCsN;
  dev.queue_size = 1;
  dev.cs_ena_pretrans = 0;
  dev.cs_ena_posttrans = 1;
  if (spi_bus_add_device(SPI2_HOST, &dev, &s_dev) != ESP_OK) {
    ESP_LOGE(TAG, "SPI2 device add failed");
    s_dev = nullptr;
    return false;
  }
  // With the driver asleep or absent SDO floats: read ones, which fails the version check.
  gpio_set_pull_mode(static_cast<gpio_num_t>(board::kPinTmcMiso), GPIO_PULLUP_ONLY);
  return true;
}

uint8_t write(uint8_t addr, uint32_t value) {
  return xfer(tmc5240::encodeWrite(addr, value)).status;
}

uint8_t readMany(const uint8_t* addrs, size_t n, uint32_t* values) {
  uint8_t status = 0xFF;
  if (n == 0) return status;
  xfer(tmc5240::encodeRead(addrs[0]));
  for (size_t i = 0; i < n; ++i) {
    // The datagram that fetches reply i already requests register i + 1.
    const uint8_t next = i + 1 < n ? addrs[i + 1] : addrs[i];
    const tmc5240::Reply r = xfer(tmc5240::encodeRead(next));
    values[i] = r.data;
    status = r.status;
  }
  return status;
}

uint32_t read(uint8_t addr, uint8_t* status) {
  uint32_t v = 0;
  const uint8_t s = readMany(&addr, 1, &v);
  if (status) *status = s;
  return v;
}

}  // namespace tmc

// ------------------------------------------------------------------ MT6701
namespace enc {

namespace {
const char* TAG = "enc";
spi_device_handle_t s_dev = nullptr;
}  // namespace

bool init() {
  spi_bus_config_t bus = {};
  bus.mosi_io_num = -1;
  bus.miso_io_num = board::kPinEncDo;
  bus.sclk_io_num = board::kPinEncClk;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = 4;
  if (spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_DISABLED) != ESP_OK) {
    ESP_LOGE(TAG, "SPI3 init failed");
    return false;
  }
  spi_device_interface_config_t dev = {};
  dev.mode = 2;                       // clock idles high, data sampled on the falling edge
  dev.clock_speed_hz = 1000000;
  dev.spics_io_num = board::kPinEncCsN;
  dev.queue_size = 1;
  dev.flags = SPI_DEVICE_HALFDUPLEX;  // read only; lets CSN lead the clock
  dev.cs_ena_pretrans = 2;            // CSN low at least 100 ns before the first clock edge
  if (spi_bus_add_device(SPI3_HOST, &dev, &s_dev) != ESP_OK) {
    ESP_LOGE(TAG, "SPI3 device add failed");
    s_dev = nullptr;
    return false;
  }
  // The bus driver took the pin over: put the pull-up back so a missing encoder reads ones.
  gpio_set_pull_mode(static_cast<gpio_num_t>(board::kPinEncDo), GPIO_PULLUP_ONLY);
  return true;
}

uint32_t readRaw() {
  if (!s_dev) return 0xFFFFFFFF;
  spi_transaction_t t = {};
  t.flags = SPI_TRANS_USE_RXDATA;
  t.length = 0;
  t.rxlength = 32;
  if (spi_device_polling_transmit(s_dev, &t) != ESP_OK) return 0xFFFFFFFF;
  return (static_cast<uint32_t>(t.rx_data[0]) << 24) | (static_cast<uint32_t>(t.rx_data[1]) << 16) |
         (static_cast<uint32_t>(t.rx_data[2]) << 8) | static_cast<uint32_t>(t.rx_data[3]);
}

}  // namespace enc
