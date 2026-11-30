// TMC5240 bring-up and motion through its ramp generator.
#pragma once

#include <cstdint>

#include "settings.h"

namespace motion {

struct Sample {
  uint8_t  spi_status = 0;
  int32_t  xactual = 0;        // microsteps
  int32_t  vactual = 0;        // signed register units
  uint32_t ramp_stat = 0;
};

class Driver {
 public:
  enum class Mode : uint8_t { Idle, Position, Velocity, Stopping };

  struct InitResult {
    bool    ok = false;
    uint8_t version = 0;         // IOIN version field, 0x40 expected
    bool    ov_verified = false; // the OV output toggled in the self-test
    int     ov_idle_level = 1;   // TMC_OV pin level without overvoltage
    int32_t vsupply_mV = 0;      // the driver's own reading of VMOT
    uint32_t gstat = 0;          // GSTAT after clearing: flags that cannot be cleared
  };

  // Call once SLEEPN has been high for the wake time. Writes the whole configuration,
  // verifies it, loads x0 as the position and tests the OV output. The bridge stays off
  // (DRV_ENN is the controller's business).
  InitResult init(const settings::Settings& s, int32_t run_mA, int32_t x0, int32_t vbus_mV);
  // The driver lost power or was put to sleep: forget the motion state.
  void lost();

  // New limits take effect with the next command (and at once when idle).
  void setLimits(const settings::Settings& s, int32_t run_mA, int32_t vbus_mV);
  // may_change_range: only at standstill. While moving the current is scaled inside the
  // range chosen earlier (a budget derate only ever lowers it, so that always fits).
  // Returns false if the current had to be clamped to the present range: call again
  // at standstill.
  bool setCurrent(int32_t run_mA, int32_t hold_pct, bool may_change_range);

  void moveTo(int32_t x_usteps);
  void run(double usteps_per_s);   // signed
  void stop();                     // ramp to standstill
  // Call with every sample: finishes a stop and tracks arrival.
  void update(const Sample& s);

  // Braking guard: freeze the velocity / continue with the deceleration scaled.
  void hold();
  void resume(uint16_t decel_scale_q8);
  void resetDecelScale() { scale_q8_ = 256; }

  // Rewrite the position at standstill (zero, encoder sync).
  void setPosition(int32_t x_usteps);

  Sample sample();

  Mode mode() const { return mode_; }
  bool held() const { return held_; }
  int32_t target() const { return target_; }
  int32_t runCurrent_mA() const { return actual_mA_; }
  // Deceleration in use after the braking model and guard, rpm/s.
  int32_t effectiveDecel_rpm_s() const { return eff_decel_rpm_s_; }

 private:
  int32_t decelReg(double speed_usteps_s);
  void applyPosition();
  void applyVelocity();
  void applyStop();
  void apply();

  settings::Settings set_;
  int32_t run_mA_ = 0;
  int32_t vbus_mV_ = 20000;
  int32_t actual_mA_ = 0;
  uint8_t range_ = 2;
  Mode mode_ = Mode::Idle;
  bool held_ = false;
  uint16_t scale_q8_ = 256;
  int32_t target_ = 0;
  double velocity_ = 0;         // commanded, microsteps/s, signed
  int32_t last_vactual_ = 0;
  int32_t eff_decel_rpm_s_ = 0;
};

}  // namespace motion
