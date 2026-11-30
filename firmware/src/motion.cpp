#include "motion.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "board.h"
#include "drivers.h"
#include "hal.h"
#include "regen.h"
#include "tmc5240.h"
#include "units.h"

namespace motion {

namespace {
const char* TAG = "motion";
using namespace tmc5240;

// Waits up to timeout_ms for TMC_OV to reach (or leave) a level.
bool waitOvLevel(int level, bool equal, int timeout_ms) {
  for (int i = 0; i < timeout_ms; ++i) {
    if ((hal::ovLevel() == level) == equal) return true;
    vTaskDelay(pdMS_TO_TICKS(1));
  }
  return (hal::ovLevel() == level) == equal;
}
}  // namespace

Driver::InitResult Driver::init(const settings::Settings& s, int32_t run_mA, int32_t x0,
                                int32_t vbus_mV) {
  InitResult r;
  set_ = s;
  run_mA_ = run_mA;
  vbus_mV_ = vbus_mV;
  mode_ = Mode::Idle;
  held_ = false;
  scale_q8_ = 256;
  target_ = x0;
  velocity_ = 0;
  last_vactual_ = 0;

  // 1. Is it there? The version field reads 0x00 or 0xFF with no driver on the bus.
  uint8_t st = 0;
  const uint32_t ioin = tmc::read(reg::IOIN, &st);
  r.version = ioinVersion(ioin);
  if (r.version == 0x00 || r.version == 0xFF) {
    ESP_LOGE(TAG, "TMC5240 does not answer (IOIN 0x%08lx)", static_cast<unsigned long>(ioin));
    return r;
  }
  if (r.version != kVersionTmc5240)
    ESP_LOGW(TAG, "unexpected driver version 0x%02X (0x40 expected)", r.version);
  if (!(ioin & kIoinExtResDet))
    ESP_LOGW(TAG, "driver does not see the 15k IREF resistor: current scale is not what is assumed");
  if (ioin & kIoinAdcErr) ESP_LOGW(TAG, "driver reports an ADC error");
  const uint32_t gstat0 = tmc::read(reg::GSTAT);
  ESP_LOGI(TAG, "TMC5240 awake: version 0x%02X, GSTAT 0x%02lx", r.version,
           static_cast<unsigned long>(gstat0));

  // 2. Configuration. Everything is written: the registers were lost with VMOT.
  InitParams p;
  p.current = currentFor(run_mA, s.hold_pct, board::kTmcRref_ohm);
  p.shaft = s.shaft != 0;
  p.stealthchop = s.stealth != 0;
  p.ov_threshold_mV = board::kVmotMax_mV;
  p.xactual = x0;
  p.vmax_reg = velocityToReg(units::rpmToUstepsPerSec(s.vmax_rpm));
  p.amax_reg = accelToReg(units::rpmToUstepsPerSec(s.accel_rpm_s));
  p.dmax_reg = decelReg(units::rpmToUstepsPerSec(s.vmax_rpm));
  range_ = p.current.range;
  actual_mA_ = p.current.actual_rms_mA;

  RegWrite seq[40];
  const size_t n = buildInit(p, seq, 40);
  if (n == 0) return r;
  uint32_t gconf_written = 0, chopconf_written = 0;
  for (size_t i = 0; i < n; ++i) {
    tmc::write(seq[i].addr, seq[i].value);
    if (seq[i].addr == reg::GCONF) gconf_written = seq[i].value;
    if (seq[i].addr == reg::CHOPCONF) chopconf_written = seq[i].value;
  }

  // 3. Read back two registers and check the reset flag is gone.
  const uint8_t check[] = {reg::GCONF, reg::CHOPCONF, reg::GSTAT, reg::XACTUAL};
  uint32_t val[4] = {0, 0, 0, 0};
  tmc::readMany(check, 4, val);
  if (val[0] != gconf_written || val[1] != chopconf_written ||
      static_cast<int32_t>(val[3]) != x0) {
    ESP_LOGE(TAG, "read-back mismatch: GCONF 0x%lx/0x%lx CHOPCONF 0x%lx/0x%lx XACTUAL %ld/%ld",
             static_cast<unsigned long>(val[0]), static_cast<unsigned long>(gconf_written),
             static_cast<unsigned long>(val[1]), static_cast<unsigned long>(chopconf_written),
             static_cast<long>(static_cast<int32_t>(val[3])), static_cast<long>(x0));
    return r;
  }
  r.gstat = val[2];
  if (val[2] & kGstatReset) {
    // Flags that clear on read rather than on write are gone after this second read.
    r.gstat = tmc::read(reg::GSTAT);
    if (r.gstat & kGstatReset) {
      ESP_LOGE(TAG, "driver keeps reporting a reset (GSTAT 0x%lx)", static_cast<unsigned long>(r.gstat));
      return r;
    }
  }
  if (r.gstat) ESP_LOGW(TAG, "GSTAT flags that stay set after clearing: 0x%lx", static_cast<unsigned long>(r.gstat));

  // 4. OV output self-test. Its polarity could not be confirmed from the datasheet, so it
  //    is measured: with the threshold at 23 V the pin shows its idle level; with the
  //    threshold moved below VMOT it must change.
  r.ov_idle_level = hal::ovLevel();
  tmc::write(reg::OTW_OV_VTH, otwOvVth(10000, 120));
  const bool went_active = waitOvLevel(r.ov_idle_level, false, 20);
  tmc::write(reg::OTW_OV_VTH, otwOvVth(board::kVmotMax_mV, 120));
  const bool came_back = waitOvLevel(r.ov_idle_level, true, 20);
  r.ov_verified = went_active && came_back;
  if (!r.ov_verified)
    ESP_LOGW(TAG, "TMC_OV self-test failed (active %d, released %d): VMOT is guarded by the ADC only",
             went_active, came_back);

  r.vsupply_mV = supplyAdcTo_mV(tmc::read(reg::ADC_VSUPPLY_AIN));
  ESP_LOGI(TAG, "driver configured: %ld mA rms (range %u, scaler %u), driver sees VS = %ld mV, OV idle %d%s",
           static_cast<long>(actual_mA_), p.current.range, p.current.global_scaler,
           static_cast<long>(r.vsupply_mV), r.ov_idle_level, r.ov_verified ? "" : " (unverified)");
  r.ok = true;
  return r;
}

void Driver::lost() {
  mode_ = Mode::Idle;
  held_ = false;
  velocity_ = 0;
  last_vactual_ = 0;
}

void Driver::setLimits(const settings::Settings& s, int32_t run_mA, int32_t vbus_mV) {
  set_ = s;
  run_mA_ = run_mA;
  vbus_mV_ = vbus_mV;
  if (mode_ == Mode::Idle) applyPosition();  // target unchanged: only the ramp values are refreshed
}

bool Driver::setCurrent(int32_t run_mA, int32_t hold_pct, bool may_change_range) {
  CurrentSetting c = currentFor(run_mA, hold_pct, board::kTmcRref_ohm);
  bool complete = true;
  if (c.range != range_) {
    if (may_change_range) {
      range_ = c.range;
      tmc::write(reg::DRV_CONF, (2u << 4) | range_);
    } else {
      // A higher range is needed but must wait; a lower one only costs resolution.
      complete = c.range < range_;
      c = currentInRange(run_mA, hold_pct, board::kTmcRref_ohm, range_);
    }
  }
  tmc::write(reg::GLOBAL_SCALER, c.global_scaler);
  tmc::write(reg::IHOLD_IRUN, iholdIrun(c.ihold, c.irun, 7, 0));
  run_mA_ = run_mA;
  set_.hold_pct = hold_pct;
  actual_mA_ = c.actual_rms_mA;
  return complete;
}

int32_t Driver::decelReg(double speed_usteps_s) {
  regen::Model m;
  m.inertia_gcm2 = set_.inertia_gcm2;
  m.run_mA = actual_mA_ > 0 ? actual_mA_ : run_mA_;
  m.vbus_mV = vbus_mV_;
  double decel = units::rpmToUstepsPerSec(set_.decel_rpm_s);
  const double limit_rps2 = regen::maxDecel_rps2(std::fabs(speed_usteps_s) / board::kUstepsPerRev, m);
  if (limit_rps2 < regen::kNoLimit) decel = std::min(decel, limit_rps2 * board::kUstepsPerRev);
  decel = decel * scale_q8_ / 256.0;
  const int32_t r = accelToReg(decel);
  eff_decel_rpm_s_ = static_cast<int32_t>(std::lround(units::ustepsPerSecToRpm(regToAccel(r))));
  return r;
}

void Driver::applyPosition() {
  const double vmax = units::rpmToUstepsPerSec(set_.vmax_rpm);
  const uint32_t d = static_cast<uint32_t>(decelReg(std::max(vmax, std::fabs(regToVelocity(last_vactual_)))));
  tmc::write(reg::AMAX, static_cast<uint32_t>(accelToReg(units::rpmToUstepsPerSec(set_.accel_rpm_s))));
  tmc::write(reg::DMAX, d);
  tmc::write(reg::D1, d);
  tmc::write(reg::D2, d);
  // Target and mode before VMAX: coming from velocity mode (after a stop VMAX is 0
  // there), a non-zero VMAX written first would start the motor until the mode changes.
  tmc::write(reg::XTARGET, static_cast<uint32_t>(target_));
  if (!held_) tmc::write(reg::RAMPMODE, kModePosition);
  tmc::write(reg::VMAX, static_cast<uint32_t>(velocityToReg(vmax)));
}

void Driver::applyVelocity() {
  // In velocity mode AMAX is used for speeding up and for slowing down, so it has to
  // respect the braking limit at the highest speed involved.
  const double v_now = std::fabs(regToVelocity(last_vactual_));
  const int32_t d = decelReg(std::max(std::fabs(velocity_), v_now));
  const int32_t a = accelToReg(units::rpmToUstepsPerSec(set_.accel_rpm_s));
  tmc::write(reg::AMAX, static_cast<uint32_t>(std::min(a, d)));
  tmc::write(reg::VMAX, static_cast<uint32_t>(velocityToReg(velocity_)));
  if (!held_) tmc::write(reg::RAMPMODE, velocity_ >= 0 ? kModeVelPos : kModeVelNeg);
}

void Driver::applyStop() {
  const int32_t d = decelReg(std::fabs(regToVelocity(last_vactual_)));
  tmc::write(reg::AMAX, static_cast<uint32_t>(d));
  tmc::write(reg::VMAX, 0);
  if (!held_) tmc::write(reg::RAMPMODE, kModeVelPos);  // velocity mode towards 0
}

void Driver::apply() {
  switch (mode_) {
    case Mode::Idle:
    case Mode::Position: applyPosition(); break;
    case Mode::Velocity: applyVelocity(); break;
    case Mode::Stopping: applyStop(); break;
  }
}

void Driver::moveTo(int32_t x_usteps) {
  target_ = x_usteps;
  mode_ = Mode::Position;
  applyPosition();
}

void Driver::run(double usteps_per_s) {
  velocity_ = usteps_per_s;
  mode_ = Mode::Velocity;
  applyVelocity();
}

void Driver::stop() {
  if (mode_ == Mode::Idle) return;
  mode_ = Mode::Stopping;
  applyStop();
}

void Driver::update(const Sample& s) {
  last_vactual_ = s.vactual;
  const bool standstill = s.vactual == 0 && (s.ramp_stat & kRampVzero);
  if (held_) return;
  if (mode_ == Mode::Stopping && standstill) {
    // Standing: make the present position the target and return to position mode.
    target_ = s.xactual;
    mode_ = Mode::Idle;
    applyPosition();
  } else if (mode_ == Mode::Position && standstill && (s.ramp_stat & kRampPositionReached)) {
    mode_ = Mode::Idle;
  }
}

void Driver::hold() {
  held_ = true;
  tmc::write(reg::RAMPMODE, kModeHold);
}

void Driver::resume(uint16_t decel_scale_q8) {
  scale_q8_ = decel_scale_q8;
  held_ = false;
  apply();
}

void Driver::setPosition(int32_t x_usteps) {
  tmc::write(reg::RAMPMODE, kModeHold);
  tmc::write(reg::XACTUAL, static_cast<uint32_t>(x_usteps));
  tmc::write(reg::XTARGET, static_cast<uint32_t>(x_usteps));
  target_ = x_usteps;
  mode_ = Mode::Idle;
  held_ = false;
  tmc::write(reg::RAMPMODE, kModePosition);
}

Sample Driver::sample() {
  static const uint8_t addrs[] = {reg::XACTUAL, reg::VACTUAL, reg::RAMP_STAT};
  uint32_t v[3] = {0, 0, 0};
  Sample s;
  s.spi_status = tmc::readMany(addrs, 3, v);
  s.xactual = static_cast<int32_t>(v[0]);
  s.vactual = signExtend24(v[1]);
  s.ramp_stat = v[2];
  return s;
}

}  // namespace motion
