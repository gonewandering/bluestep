// Lost-step check: compares the position measured by the encoder with the position
// the ramp generator has commanded (XACTUAL), both in microsteps.
#pragma once

#include <cstdint>

#include "board.h"

namespace loststep {

// Maps encoder counts to microsteps in the ramp generator's coordinate frame.
class PositionMap {
 public:
  // dir: +1 if encoder counts rise when XACTUAL rises, -1 otherwise.
  void setDirection(int dir) { dir_ = dir < 0 ? -1 : 1; }
  int direction() const { return dir_; }
  // Make enc_counts correspond to xactual from now on.
  void sync(int64_t enc_counts, int32_t xactual) {
    offset_ = static_cast<int64_t>(xactual) - scale(enc_counts);
    synced_ = true;
  }
  bool synced() const { return synced_; }
  int32_t toUsteps(int64_t enc_counts) const {
    return static_cast<int32_t>(scale(enc_counts) + offset_);
  }

 private:
  int64_t scale(int64_t enc_counts) const {
    // 51200 microsteps per 16384 counts = 25 / 8, exactly.
    const int64_t n = enc_counts * dir_ * board::kUstepsPerRev;
    const int64_t d = board::kEncoderCountsPerRev;
    return (n >= 0 ? n + d / 2 : n - d / 2) / d;
  }
  int dir_ = 1;
  int64_t offset_ = 0;
  bool synced_ = false;
};

class Detector {
 public:
  struct Config {
    // A stepper that slips settles a whole electrical cycle (4 full steps) away.
    // Two full steps (3.6 degrees) leaves room for load angle and encoder error.
    int32_t  base_tol_usteps = 2 * board::kMicrosteps;
    // XACTUAL and the encoder are sampled at slightly different times.
    uint32_t skew_us = 2000;
    int      trip_count = 5;  // consecutive samples over tolerance
  };

  Detector() : Detector(Config()) {}
  explicit Detector(const Config& cfg) : cfg_(cfg) {}

  // Returns true while tripped. Tripping latches until reset().
  bool update(int32_t xactual, int32_t enc_usteps, int32_t velocity_usteps_s);

  int32_t deviation() const { return deviation_; }
  bool tripped() const { return tripped_; }
  int32_t tolerance(int32_t velocity_usteps_s) const;
  void reset() { tripped_ = false; over_ = 0; deviation_ = 0; }

 private:
  Config cfg_;
  int32_t deviation_ = 0;
  int over_ = 0;
  bool tripped_ = false;
};

}  // namespace loststep
