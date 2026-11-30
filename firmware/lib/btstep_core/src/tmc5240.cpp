#include "tmc5240.h"

#include <algorithm>
#include <cmath>

namespace tmc5240 {

Datagram encodeWrite(uint8_t addr, uint32_t value) {
  Datagram d;
  d.b[0] = static_cast<uint8_t>(addr | 0x80);
  d.b[1] = static_cast<uint8_t>(value >> 24);
  d.b[2] = static_cast<uint8_t>(value >> 16);
  d.b[3] = static_cast<uint8_t>(value >> 8);
  d.b[4] = static_cast<uint8_t>(value);
  return d;
}

Datagram encodeRead(uint8_t addr) {
  Datagram d;
  d.b[0] = static_cast<uint8_t>(addr & 0x7F);
  d.b[1] = d.b[2] = d.b[3] = d.b[4] = 0;
  return d;
}

Reply decodeReply(const uint8_t b[5]) {
  Reply r;
  r.status = b[0];
  r.data = (static_cast<uint32_t>(b[1]) << 24) | (static_cast<uint32_t>(b[2]) << 16) |
           (static_cast<uint32_t>(b[3]) << 8) | static_cast<uint32_t>(b[4]);
  return r;
}

// KIFS in mA*ohm (A*kOhm * 1e6): 11.75, 24, 36, 36.
static constexpr int64_t kKifs[4] = {11750000, 24000000, 36000000, 36000000};

int32_t fullScalePeak_mA(uint8_t range, int32_t rref_ohm) {
  if (rref_ohm <= 0) return 0;
  return static_cast<int32_t>(kKifs[range & 3] / rref_ohm);
}

CurrentSetting currentInRange(int32_t rms_mA, int32_t hold_percent, int32_t rref_ohm,
                              uint8_t range) {
  CurrentSetting s;
  s.range = static_cast<uint8_t>(range & 3);
  rms_mA = std::max<int32_t>(rms_mA, 0);
  hold_percent = std::clamp<int32_t>(hold_percent, 0, 100);
  const double fs_rms = fullScalePeak_mA(s.range, rref_ohm) / std::sqrt(2.0);
  if (fs_rms <= 0) return s;

  const double ratio = std::min(rms_mA / fs_rms, 1.0);
  int gs = static_cast<int>(std::lround(ratio * 256.0));
  gs = std::clamp(gs, 32, 256);                      // 1..31 are not allowed
  int cs = static_cast<int>(std::lround(ratio * 256.0 / gs * 32.0)) - 1;
  cs = std::clamp(cs, 0, 31);                        // below 32/256 the current scale takes over

  s.global_scaler = static_cast<uint8_t>(gs == 256 ? 0 : gs);
  s.irun = static_cast<uint8_t>(cs);
  s.ihold = static_cast<uint8_t>(
      std::clamp(static_cast<int>(std::lround((cs + 1) * hold_percent / 100.0)) - 1, 0, 31));
  s.actual_rms_mA = static_cast<int32_t>(std::lround(fs_rms * gs / 256.0 * (cs + 1) / 32.0));
  return s;
}

CurrentSetting currentFor(int32_t rms_mA, int32_t hold_percent, int32_t rref_ohm) {
  // Lowest range whose full scale reaches the requested current.
  uint8_t range = 2;
  for (uint8_t r = 0; r <= 2; ++r) {
    if (fullScalePeak_mA(r, rref_ohm) / std::sqrt(2.0) >= rms_mA) { range = r; break; }
  }
  return currentInRange(rms_mA, hold_percent, rref_ohm, range);
}

static constexpr double kTwo24 = 16777216.0;
static constexpr double kTwo41 = 2199023255552.0;

int32_t velocityToReg(double usteps_per_s) {
  const double r = std::fabs(usteps_per_s) * kTwo24 / kFclk_Hz;
  return static_cast<int32_t>(std::min(std::lround(r), static_cast<long>(kVmaxLimit)));
}

double regToVelocity(int32_t reg) { return reg * kFclk_Hz / kTwo24; }

int32_t accelToReg(double usteps_per_s2) {
  const double r = std::fabs(usteps_per_s2) * kTwo41 / (kFclk_Hz * kFclk_Hz);
  return static_cast<int32_t>(std::clamp(std::lround(r), 1L, static_cast<long>(kAccLimit)));
}

double regToAccel(int32_t reg) { return reg * (kFclk_Hz * kFclk_Hz) / kTwo41; }

int32_t supplyAdcTo_mV(uint32_t adc) {
  return static_cast<int32_t>(std::lround((adc & 0x1FFF) * 9.732));
}

uint32_t supply_mV_toAdc(int32_t mV) {
  return static_cast<uint32_t>(std::clamp(std::lround(mV / 9.732), 0L, 0x1FFFL));
}

int32_t tempAdcTo_dC(uint32_t adc) {
  return static_cast<int32_t>(std::lround((static_cast<int32_t>(adc & 0x1FFF) - 2038) / 0.77));
}

uint32_t temp_C_toAdc(int32_t deg_c) {
  return static_cast<uint32_t>(std::clamp(std::lround(deg_c * 7.7 + 2038), 0L, 0x1FFFL));
}

uint32_t chopconf(uint8_t toff, uint8_t hstrt, uint8_t hend, uint8_t tbl, uint8_t tpfd,
                  uint8_t mres) {
  return (toff & 0xFu) | ((hstrt & 0x7u) << 4) | ((hend & 0xFu) << 7) | ((tbl & 0x3u) << 15) |
         ((tpfd & 0xFu) << 20) | ((mres & 0xFu) << 24);
}

uint32_t iholdIrun(uint8_t ihold, uint8_t irun, uint8_t iholddelay, uint8_t irundelay) {
  return (ihold & 0x1Fu) | ((irun & 0x1Fu) << 8) | ((iholddelay & 0xFu) << 16) |
         ((irundelay & 0xFu) << 24);
}

uint32_t otwOvVth(int32_t ov_mV, int32_t otpw_C) {
  return supply_mV_toAdc(ov_mV) | (temp_C_toAdc(otpw_C) << 16);
}

size_t buildInit(const InitParams& p, RegWrite* out, size_t max) {
  const int32_t amax = std::clamp<int32_t>(p.amax_reg, 1, kAccLimit);
  const int32_t dmax = std::clamp<int32_t>(p.dmax_reg, 1, kAccLimit);
  const int32_t vmax = std::clamp<int32_t>(p.vmax_reg, 0, kVmaxLimit);

  const RegWrite seq[] = {
      // Clear the reset and error flags left by the wake-up.
      {reg::GSTAT, kGstatAll},
      // DIAG0 reports driver errors and the overtemperature pre-warning, open drain.
      {reg::GCONF, kGconfMultistepFilt | kGconfDiag0Error | kGconfDiag0Otpw |
                       (p.shaft ? kGconfShaft : 0u) | (p.stealthchop ? kGconfEnPwmMode : 0u)},
      // Current range first, then the scaler, then the run/hold currents.
      {reg::DRV_CONF, (2u << 4) /* slope control, reset value */ | (p.current.range & 3u)},
      {reg::GLOBAL_SCALER, p.current.global_scaler},
      {reg::IHOLD_IRUN, iholdIrun(p.current.ihold, p.current.irun, 7, 0)},
      {reg::TPOWERDOWN, 10},
      // SpreadCycle with the reset-default timing, written out so it does not depend on
      // the reset state: TOFF 3, HSTRT 5, HEND 2, TBL 2, TPFD 4, 256 microsteps.
      {reg::CHOPCONF, chopconf(3, 5, 2, 2, 4, 0)},
      {reg::TPWMTHRS, 0},
      // Overvoltage output and overtemperature pre-warning thresholds.
      {reg::OTW_OV_VTH, otwOvVth(p.ov_threshold_mV, p.otpw_C)},
      // No stop switches: REFL shares the AUX input, which is not used yet.
      {reg::SW_MODE, 0},
      // Ramp generator. Hold mode while XACTUAL is written so nothing can move.
      {reg::RAMPMODE, kModeHold},
      {reg::XACTUAL, static_cast<uint32_t>(p.xactual)},
      {reg::XTARGET, static_cast<uint32_t>(p.xactual)},
      {reg::VSTART, 0},
      {reg::A1, 0},
      {reg::V1, 0},          // 0: one acceleration and one deceleration segment only
      {reg::A2, 0},
      {reg::V2, 0},
      {reg::AMAX, static_cast<uint32_t>(amax)},
      {reg::DMAX, static_cast<uint32_t>(dmax)},
      {reg::D1, static_cast<uint32_t>(dmax)},   // must not be 0 in positioning mode
      {reg::D2, static_cast<uint32_t>(dmax)},   // must not be 0 in positioning mode
      {reg::VSTOP, 10},
      {reg::TZEROWAIT, 0},
      {reg::TVMAX, 0},
      {reg::VMAX, static_cast<uint32_t>(vmax)},
      {reg::RAMPMODE, kModePosition},
  };
  const size_t n = sizeof(seq) / sizeof(seq[0]);
  if (!out || max < n) return 0;
  for (size_t i = 0; i < n; ++i) out[i] = seq[i];
  return n;
}

}  // namespace tmc5240
