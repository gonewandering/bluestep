// Keeping VMOT under 23 V while the motor brakes (docs/design-review.md finding 6, rule 7).
//
// The VMOT eFuse blocks reverse current, so braking energy can only go into the bulk
// capacitor and, above about 24.4 V, the TVS diode. Two layers:
//
//   1. maxDecel_rps2(): a static limit from an energy model. The winding copper loss
//      absorbs braking power; whatever exceeds it charges the capacitor. The limit is
//      the deceleration at which the capacitor just stays under the soft threshold.
//      It depends on the load inertia, which only the user knows ("set inertia").
//   2. Guard: watches VMOT (and the TMC5240 OV output) during motion. At the soft
//      threshold deceleration is suspended (the ramp generator is put in hold mode,
//      so the motor draws power again), then resumed at half the rate. At the hard
//      threshold, or when OV asserts, it reports a fault.
//
// Neither layer has been tried on hardware.
#pragma once

#include <cstdint>

#include "board.h"

namespace regen {

struct Model {
  int32_t inertia_gcm2 = 1000;  // rotor + load. Default is about 20 x the bare rotor
  int32_t run_mA       = board::kMotorRun_mA;
  int32_t motor_r_mOhm = board::kMotorR_mOhm_cold;  // cold: least loss, most regen
  int32_t cap_nF       = board::kVmotCap_nF;
  int32_t vbus_mV      = 20000;  // where VMOT sits before braking
  int32_t vlimit_mV    = 22000;  // voltage the capacitor may be charged to
  double  safety       = 0.5;    // fraction of the modelled limit that is used
};

constexpr double kNoLimit = 1e9;

// Largest constant deceleration (rev/s^2) from the given speed that keeps VMOT under
// vlimit_mV. Returns kNoLimit when the capacitor can take the whole kinetic energy.
double maxDecel_rps2(double speed_rps, const Model& m);

class Guard {
 public:
  enum class Action : uint8_t {
    None,
    Hold,     // stop decelerating now: put the ramp generator in hold mode
    Resume,   // VMOT recovered: continue with decelScale() applied
    Fault,    // hard limit or OV: switch the bridge off and latch a fault
    Timeout,  // VMOT did not recover while holding: fault
  };

  struct Config {
    // Soft threshold: 22 V, or 1 V above the supply if that is higher (a 20 V source may
    // sit at 21 V and the ADC adds a few percent), but never closer than 0.3 V to hard.
    int32_t  soft_mV            = 22000;
    int32_t  soft_above_vbus_mV = 1000;
    int32_t  soft_to_hard_mV    = 300;
    int32_t  hysteresis_mV      = 500;   // resume this far under the soft threshold
    int32_t  hard_mV            = board::kVmotMax_mV;
    uint32_t max_hold_ms        = 200;
    uint16_t min_scale_q8       = 16;    // deceleration is never scaled below 1/16
  };

  Guard() : Guard(Config()) {}
  explicit Guard(const Config& cfg) : cfg_(cfg) {}

  // Call every control cycle while the driver is awake.
  //   vbus_mV: the supply, which is where VMOT rests when nothing is braking.
  //   moving: the ramp generator has non-zero velocity.
  Action update(uint32_t now_ms, int32_t vmot_mV, int32_t vbus_mV, bool ov_active, bool moving);

  // The soft threshold in force for a supply voltage.
  int32_t softThreshold_mV(int32_t vbus_mV) const;

  bool holding() const { return holding_; }
  bool limited() const { return scale_q8_ < 256; }
  // Factor to apply to the configured deceleration, in 1/256.
  uint16_t decelScale_q8() const { return scale_q8_; }
  // Forget the learned scale (new enable, or the user changed the ramp settings).
  void reset() { holding_ = false; scale_q8_ = 256; }

 private:
  Config cfg_;
  bool holding_ = false;
  uint32_t t_hold_ms_ = 0;
  uint16_t scale_q8_ = 256;
};

}  // namespace regen
