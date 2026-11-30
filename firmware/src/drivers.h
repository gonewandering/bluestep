// Bus drivers for the three chips: CH224Q (I2C), TMC5240 (SPI), MT6701 (SSI).
// All of them are used from the control task only.
#pragma once

#include <cstddef>
#include <cstdint>

#include "ch224q.h"

namespace pd {

struct Info {
  bool    present = false;     // the CH224Q answered on I2C
  uint8_t addr = 0;
  uint8_t raw_status = 0;
  ch224q::Status status;
  bool    contract = false;    // PD handshake done
  int32_t source_mA = 0;       // register 0x50, valid with a contract
  int     npdo = 0;            // decoded source capabilities (0 if not readable)
  ch224q::Pdo pdo[7];
  int32_t contract_mV = 0;     // from the capabilities: highest fixed level up to 20 V
};

bool init();
// Reads status and current; reads the source capabilities when a contract appears.
// Returns false if the chip did not answer.
bool poll(Info& info);

}  // namespace pd

namespace tmc {

bool init();
// One 40-bit datagram each. Returns the SPI status byte.
uint8_t write(uint8_t addr, uint32_t value);
// Reads n registers with n + 1 datagrams (each reply arrives one datagram late).
// Returns the status byte of the last reply.
uint8_t readMany(const uint8_t* addrs, size_t n, uint32_t* values);
uint32_t read(uint8_t addr, uint8_t* status = nullptr);

}  // namespace tmc

namespace enc {

bool init();
// Clocks 32 bits out of the MT6701. First sampled bit is bit 31.
uint32_t readRaw();

}  // namespace enc
