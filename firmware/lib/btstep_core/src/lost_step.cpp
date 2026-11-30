#include "lost_step.h"

#include <cstdlib>

namespace loststep {

int32_t Detector::tolerance(int32_t velocity_usteps_s) const {
  const int64_t v = std::llabs(static_cast<int64_t>(velocity_usteps_s));
  return cfg_.base_tol_usteps + static_cast<int32_t>(v * cfg_.skew_us / 1000000);
}

bool Detector::update(int32_t xactual, int32_t enc_usteps, int32_t velocity_usteps_s) {
  // Wrap-safe difference of two 32-bit positions.
  deviation_ = static_cast<int32_t>(static_cast<uint32_t>(enc_usteps) -
                                    static_cast<uint32_t>(xactual));
  const int64_t mag = std::llabs(static_cast<int64_t>(deviation_));
  if (mag > tolerance(velocity_usteps_s)) {
    if (over_ < cfg_.trip_count) ++over_;
    if (over_ >= cfg_.trip_count) tripped_ = true;
  } else {
    over_ = 0;
  }
  return tripped_;
}

}  // namespace loststep
