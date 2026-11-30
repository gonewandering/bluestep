// CH224Q USB-PD sink controller: register map and decoding (WCH CH224 datasheet V2.0, 5.2.3).
#pragma once

#include <cstddef>
#include <cstdint>

namespace ch224q {

constexpr uint8_t kRegStatus  = 0x09;  // protocol status, read only
constexpr uint8_t kRegVoltage = 0x0A;  // voltage request, write only (not used: R1 requests 20 V)
constexpr uint8_t kRegCurrent = 0x50;  // max current of the present PD level, 50 mA units
constexpr uint8_t kRegSrcCap  = 0x60;  // 0x60..0x8F: source capabilities as received
constexpr size_t  kSrcCapLen  = 0x30;

struct Status {
  bool bc = false;         // bit 0  BC1.2 handshake done
  bool qc2 = false;        // bit 1
  bool qc3 = false;        // bit 2
  bool pd = false;         // bit 3  PD contract
  bool epr_active = false; // bit 4
  bool epr_exists = false; // bit 5
  bool avs_exists = false; // bit 6
};

Status decodeStatus(uint8_t raw);

// Register 0x50. Only meaningful while Status::pd is set.
constexpr int32_t decodeCurrent_mA(uint8_t raw) { return static_cast<int32_t>(raw) * 50; }

struct Pdo {
  bool    fixed = false;  // fixed-supply PDO; other kinds are reported with zero values
  int32_t mV = 0;
  int32_t mA = 0;
};

// Decode the block read from 0x60..0x8F into power data objects.
//
// The datasheet says only that the block holds "the complete SRCCAP data". Two layouts
// are tried: a 2-byte PD message header followed by 4-byte little-endian PDOs, and PDOs
// from byte 0. A layout is accepted only if its first PDO is a fixed 5 V supply, which
// the PD specification requires of every source. Returns the number of PDOs, 0 if
// neither layout fits. Not yet checked against a real CH224Q.
int decodeSourceCaps(const uint8_t* raw, size_t len, Pdo* out, int max_out);

// Voltage a sink that asks for request_mV ends up with: the highest fixed PDO at or
// below the request. Also returns that PDO's current. 0 if there is none.
int32_t contractVoltage_mV(const Pdo* pdos, int n, int32_t request_mV, int32_t* mA_out);

}  // namespace ch224q
