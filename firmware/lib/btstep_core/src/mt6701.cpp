#include "mt6701.h"

namespace mt6701 {

uint8_t crc6(uint32_t data18) {
  uint8_t crc = 0;
  for (int bit = 17; bit >= 0; --bit) {
    const bool in = (data18 >> bit) & 1;
    const bool top = crc & 0x20;
    crc = static_cast<uint8_t>((crc << 1) & 0x3F);
    if (in != top) crc ^= 0x03;  // x^6 + x + 1
  }
  return crc;
}

uint32_t encodeFrame(uint16_t angle, uint8_t status) {
  const uint32_t data18 = (static_cast<uint32_t>(angle & 0x3FFF) << 4) | (status & 0xF);
  return (data18 << 6) | crc6(data18);
}

Frame decodeFrame(uint32_t frame24) {
  Frame f;
  const uint32_t data18 = (frame24 >> 6) & 0x3FFFF;
  f.angle = static_cast<uint16_t>(data18 >> 4);
  f.status = static_cast<uint8_t>(data18 & 0xF);
  f.crc = static_cast<uint8_t>(frame24 & 0x3F);
  f.crc_ok = crc6(data18) == f.crc;
  return f;
}

bool Aligner::decode(uint32_t raw32, Frame& frame) {
  static constexpr int kOrder[kOffsets] = {1, 0, 2};  // most likely first

  Frame f[kOffsets];
  for (int k = 0; k < kOffsets; ++k) {
    const uint32_t bits = extract(raw32, k);
    f[k] = decodeFrame(bits);
    if (f[k].crc_ok) {
      if (good_[k] < kLockCount) ++good_[k];
      // An all-zero capture is what a line stuck low gives, and its CRC is valid.
      // A real frame for angle 0 still has the undriven bits around it pulled high.
      if (raw32 != 0) nonzero_[k] = true;
    } else {
      good_[k] = 0;
      nonzero_[k] = false;
    }
  }

  if (locked_ >= 0) {
    if (f[locked_].crc_ok) {
      bad_run_ = 0;
      frame = f[locked_];
      return true;
    }
    if (++bad_run_ >= kUnlockCount) {
      locked_ = -1;
      bad_run_ = 0;
    }
    return false;
  }

  for (int i = 0; i < kOffsets; ++i) {
    const int k = kOrder[i];
    if (good_[k] >= kLockCount && nonzero_[k]) {
      locked_ = k;
      bad_run_ = 0;
      frame = f[k];
      return true;
    }
  }
  return false;
}

int64_t TurnTracker::update(uint16_t angle) {
  angle &= 0x3FFF;
  if (!valid_) {
    valid_ = true;
    turns_ = 0;
  } else {
    const int32_t delta = static_cast<int32_t>(angle) - static_cast<int32_t>(last_);
    if (delta > kCountsPerRev / 2) --turns_;
    else if (delta < -kCountsPerRev / 2) ++turns_;
  }
  last_ = angle;
  return counts();
}

}  // namespace mt6701
