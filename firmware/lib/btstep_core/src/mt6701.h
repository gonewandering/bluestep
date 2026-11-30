// MT6701 magnetic encoder, SSI frame decoding (MagnTek datasheet rev 0.1, section 6.7.2).
//
// Frame, MSB first: 14-bit angle D[13:0], 4-bit field status Mg[3:0], 6-bit CRC over the
// first 18 bits (polynomial x^6 + x + 1, initial value 0).
#pragma once

#include <cstdint>

namespace mt6701 {

constexpr int32_t kCountsPerRev = 16384;

enum class Field : uint8_t { Normal = 0, TooStrong = 1, TooWeak = 2, Reserved = 3 };

struct Frame {
  uint16_t angle = 0;        // 0..16383
  uint8_t  status = 0;       // Mg[3:0]
  uint8_t  crc = 0;
  bool     crc_ok = false;

  Field field() const { return static_cast<Field>(status & 0x3); }
  bool pushButton() const { return status & 0x4; }
  bool lossOfTrack() const { return status & 0x8; }
};

// CRC-6 of the 18 data bits (angle and status), MSB first.
uint8_t crc6(uint32_t data18);

// Build / decode a 24-bit frame.
uint32_t encodeFrame(uint16_t angle, uint8_t status);
Frame decodeFrame(uint32_t frame24);

// Finds the frame inside a 32-clock capture.
//
// The MT6701 puts each bit on the line at a rising clock edge and the first falling
// edge after CSN comes before any rising edge, so a host that samples on falling edges
// reads one undefined bit before D13 (offset 1). How many such bits there are depends
// on the SPI peripheral's timing, which cannot be checked without the board, so the
// aligner tries offsets 1, 0 and 2 and locks onto the one whose CRC keeps passing.
// A line stuck low never locks (all zeros has a valid CRC, so at least one capture
// with a set bit is needed). With the pull-up on ENC_DO an unconnected line reads all
// ones, which fails the CRC.
class Aligner {
 public:
  static constexpr int kOffsets = 3;
  static constexpr int kLockCount = 8;     // consecutive good frames to lock
  static constexpr int kUnlockCount = 16;  // consecutive bad frames to unlock

  // raw32: the 32 sampled bits, first sampled bit in bit 31.
  // Returns true and fills frame when a frame with a good CRC was found at the locked offset.
  bool decode(uint32_t raw32, Frame& frame);

  bool locked() const { return locked_ >= 0; }
  int offset() const { return locked_; }

  static uint32_t extract(uint32_t raw32, int offset) {
    return (raw32 >> (8 - offset)) & 0xFFFFFF;
  }

 private:
  int locked_ = -1;
  int good_[kOffsets] = {0, 0, 0};
  bool nonzero_[kOffsets] = {false, false, false};
  int bad_run_ = 0;
};

// Turns the 14-bit angle into a continuous count. Needs a sample at least every half
// revolution: at the 1 kHz poll rate that is good for any speed the motor can reach.
class TurnTracker {
 public:
  int64_t update(uint16_t angle);
  int64_t counts() const { return static_cast<int64_t>(turns_) * kCountsPerRev + last_; }
  bool valid() const { return valid_; }
  void reset() { valid_ = false; turns_ = 0; last_ = 0; }

 private:
  bool valid_ = false;
  int32_t turns_ = 0;
  uint16_t last_ = 0;
};

}  // namespace mt6701
