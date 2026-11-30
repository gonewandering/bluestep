#include "ch224q.h"

namespace ch224q {

Status decodeStatus(uint8_t raw) {
  Status s;
  s.bc         = raw & 0x01;
  s.qc2        = raw & 0x02;
  s.qc3        = raw & 0x04;
  s.pd         = raw & 0x08;
  s.epr_active = raw & 0x10;
  s.epr_exists = raw & 0x20;
  s.avs_exists = raw & 0x40;
  return s;
}

static uint32_t le32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

static Pdo decodePdo(uint32_t w) {
  Pdo p;
  if ((w >> 30) == 0) {  // fixed supply
    p.fixed = true;
    p.mV = static_cast<int32_t>((w >> 10) & 0x3FF) * 50;
    p.mA = static_cast<int32_t>(w & 0x3FF) * 10;
  }
  return p;
}

static int tryLayout(const uint8_t* raw, size_t len, size_t offset, int count, Pdo* out,
                     int max_out) {
  if (count < 1 || count > 7) return 0;
  if (offset + 4u * static_cast<size_t>(count) > len) return 0;
  const Pdo first = decodePdo(le32(raw + offset));
  if (!first.fixed || first.mV != 5000 || first.mA == 0) return 0;
  int n = 0;
  for (int i = 0; i < count && n < max_out; ++i) out[n++] = decodePdo(le32(raw + offset + 4u * i));
  return n;
}

int decodeSourceCaps(const uint8_t* raw, size_t len, Pdo* out, int max_out) {
  if (!raw || !out || max_out <= 0 || len < 4) return 0;

  // Layout A: PD message header (number of data objects in bits 14:12), then PDOs.
  if (len >= 6) {
    const uint16_t header = static_cast<uint16_t>(raw[0] | (raw[1] << 8));
    const int count = (header >> 12) & 0x7;
    const int n = tryLayout(raw, len, 2, count, out, max_out);
    if (n) return n;
  }

  // Layout B: PDOs from byte 0, terminated by an all-zero object.
  int count = 0;
  while (count < 7 && 4u * (static_cast<size_t>(count) + 1) <= len && le32(raw + 4u * count) != 0)
    ++count;
  return tryLayout(raw, len, 0, count, out, max_out);
}

int32_t contractVoltage_mV(const Pdo* pdos, int n, int32_t request_mV, int32_t* mA_out) {
  int32_t best_mV = 0, best_mA = 0;
  for (int i = 0; i < n; ++i) {
    if (pdos[i].fixed && pdos[i].mV <= request_mV && pdos[i].mV > best_mV) {
      best_mV = pdos[i].mV;
      best_mA = pdos[i].mA;
    }
  }
  if (mA_out) *mA_out = best_mA;
  return best_mV;
}

}  // namespace ch224q
