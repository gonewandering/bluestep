#include "regen.h"

#include <algorithm>
#include <cmath>

namespace regen {

double maxDecel_rps2(double speed_rps, const Model& m) {
  constexpr double kTwoPi = 6.283185307179586;
  const double j = m.inertia_gcm2 * 1e-7;                    // kg m^2
  const double w0 = std::fabs(speed_rps) * kTwoPi;           // rad/s
  if (j <= 0 || w0 <= 0) return kNoLimit;

  const double i = m.run_mA * 1e-3;
  const double p_loss = 2.0 * i * i * m.motor_r_mOhm * 1e-3;  // W, both phases
  const double c = m.cap_nF * 1e-9;
  const double v0 = m.vbus_mV * 1e-3, v1 = m.vlimit_mV * 1e-3;
  const double e_cap = v1 > v0 ? 0.5 * c * (v1 * v1 - v0 * v0) : 0.0;  // J

  // Braking power is J*a*w, of which p_loss never reaches the supply. The net energy
  // returned peaks when J*a*w has fallen to p_loss, at 0.5*J*(w0 - p_loss/(J*a))^2.
  // Setting that equal to e_cap gives the limit.
  const double w_free = std::sqrt(2.0 * e_cap / j);  // speed whose energy the capacitor takes
  if (w0 <= w_free) return kNoLimit;
  if (p_loss <= 0) return 0.0;
  const double a = p_loss / (j * (w0 - w_free));     // rad/s^2
  return std::min(a * m.safety / kTwoPi, kNoLimit);
}

int32_t Guard::softThreshold_mV(int32_t vbus_mV) const {
  const int32_t soft = std::max<int32_t>(cfg_.soft_mV, vbus_mV + cfg_.soft_above_vbus_mV);
  return std::min<int32_t>(soft, cfg_.hard_mV - cfg_.soft_to_hard_mV);
}

Guard::Action Guard::update(uint32_t now_ms, int32_t vmot_mV, int32_t vbus_mV, bool ov_active,
                            bool moving) {
  if (ov_active || vmot_mV >= cfg_.hard_mV) {
    holding_ = false;
    return Action::Fault;
  }
  const int32_t soft = softThreshold_mV(vbus_mV);
  if (holding_) {
    if (vmot_mV <= soft - cfg_.hysteresis_mV) {
      holding_ = false;
      return Action::Resume;
    }
    if (now_ms - t_hold_ms_ >= cfg_.max_hold_ms) {
      holding_ = false;
      return Action::Timeout;
    }
    return Action::None;
  }
  if (moving && vmot_mV >= soft) {
    holding_ = true;
    t_hold_ms_ = now_ms;
    scale_q8_ = std::max<uint16_t>(static_cast<uint16_t>(scale_q8_ / 2), cfg_.min_scale_q8);
    return Action::Hold;
  }
  return Action::None;
}

}  // namespace regen
