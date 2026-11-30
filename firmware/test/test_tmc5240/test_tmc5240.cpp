// TMC5240 datagram coding, register images, current scaling and unit conversion.
#include <unity.h>

#include <initializer_list>

#include <cmath>

#include "board.h"
#include "settings.h"
#include "tmc5240.h"
#include "units.h"

using namespace tmc5240;

void setUp() {}
void tearDown() {}

static void test_datagram_write() {
  const Datagram d = encodeWrite(reg::XTARGET, 0x00ABCDEF);
  const uint8_t expect[5] = {0xAD, 0x00, 0xAB, 0xCD, 0xEF};  // 0x2D with the write bit
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expect, d.b, 5);
  const Datagram neg = encodeWrite(reg::XACTUAL, static_cast<uint32_t>(-2));
  const uint8_t expect_neg[5] = {0xA1, 0xFF, 0xFF, 0xFF, 0xFE};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expect_neg, neg.b, 5);
}

static void test_datagram_read_and_reply() {
  const Datagram d = encodeRead(reg::XACTUAL);
  const uint8_t expect[5] = {0x21, 0, 0, 0, 0};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expect, d.b, 5);
  // The write bit can never leak into a read.
  TEST_ASSERT_EQUAL_HEX8(0x6F, encodeRead(0xEF).b[0]);

  const uint8_t raw[5] = {0x29, 0x12, 0x34, 0x56, 0x78};
  const Reply r = decodeReply(raw);
  TEST_ASSERT_EQUAL_HEX8(0x29, r.status);
  TEST_ASSERT_EQUAL_HEX32(0x12345678, r.data);
  TEST_ASSERT_TRUE(r.status & kSpiResetFlag);
  TEST_ASSERT_TRUE(r.status & kSpiStandstill);
  TEST_ASSERT_TRUE(r.status & kSpiPositionReached);
  TEST_ASSERT_FALSE(r.status & kSpiDriverError);
}

static void test_sign_extension() {
  TEST_ASSERT_EQUAL(-1, signExtend24(0xFFFFFF));
  TEST_ASSERT_EQUAL(-8388608, signExtend24(0x800000));
  TEST_ASSERT_EQUAL(8388607, signExtend24(0x7FFFFF));
  TEST_ASSERT_EQUAL(0, signExtend24(0));
  TEST_ASSERT_EQUAL(-1, signExtend24(0xFFFFFFFF));  // upper byte is ignored
}

static void test_full_scale_current() {
  // Design review rule 4: 15k gives 2.4 A peak in the 3 A range...
  TEST_ASSERT_EQUAL(2400, fullScalePeak_mA(2, board::kTmcRref_ohm));
  // ...and the default range gives only 0.55 A RMS.
  TEST_ASSERT_INT_WITHIN(5, 550, static_cast<int>(fullScalePeak_mA(0, 15000) / std::sqrt(2.0)));
  TEST_ASSERT_EQUAL(1600, fullScalePeak_mA(1, 15000));
  // The ranges are named after their full scale with 12k: 1 A, 2 A, 3 A.
  TEST_ASSERT_INT_WITHIN(25, 1000, fullScalePeak_mA(0, 12000));
  TEST_ASSERT_EQUAL(2000, fullScalePeak_mA(1, 12000));
  TEST_ASSERT_EQUAL(3000, fullScalePeak_mA(2, 12000));
  TEST_ASSERT_EQUAL(0, fullScalePeak_mA(2, 0));
}

static void test_run_current_for_this_board() {
  // 1.2 A RMS: 3 A range, about 71 % (design review rule 4).
  const CurrentSetting s = currentFor(1200, 50, board::kTmcRref_ohm);
  TEST_ASSERT_EQUAL(2, s.range);
  TEST_ASSERT_EQUAL(181, s.global_scaler);
  TEST_ASSERT_EQUAL(31, s.irun);
  TEST_ASSERT_EQUAL(15, s.ihold);  // 16/32 of the run current
  TEST_ASSERT_INT_WITHIN(5, 1200, s.actual_rms_mA);
  TEST_ASSERT_INT_WITHIN(1, 71, s.global_scaler * 100 / 256);

  // Lower currents drop to a lower range for better resolution.
  const CurrentSetting mid = currentFor(600, 50, 15000);
  TEST_ASSERT_EQUAL(1, mid.range);
  TEST_ASSERT_INT_WITHIN(1, 136, mid.global_scaler);
  TEST_ASSERT_INT_WITHIN(5, 600, mid.actual_rms_mA);
  const CurrentSetting low = currentFor(500, 50, 15000);
  TEST_ASSERT_EQUAL(0, low.range);
  TEST_ASSERT_INT_WITHIN(5, 500, low.actual_rms_mA);

  // Requests above what the 15k resistor allows are clamped to full scale (1697 mA).
  const CurrentSetting max = currentFor(1700, 100, 15000);
  TEST_ASSERT_EQUAL(2, max.range);
  TEST_ASSERT_EQUAL(0, max.global_scaler);  // 0 means 256/256
  TEST_ASSERT_EQUAL(31, max.irun);
  TEST_ASSERT_EQUAL(31, max.ihold);
  TEST_ASSERT_INT_WITHIN(2, 1697, max.actual_rms_mA);
  TEST_ASSERT_EQUAL(max.actual_rms_mA, currentFor(5000, 100, 15000).actual_rms_mA);

  TEST_ASSERT_EQUAL(0, currentFor(1200, 0, 15000).ihold);
}

static void test_current_scaling_is_always_legal() {
  for (int32_t mA = 0; mA <= 2000; mA += 7) {
    const CurrentSetting s = currentFor(mA, 50, 15000);
    // GLOBAL_SCALER 1..31 must never be written.
    TEST_ASSERT_TRUE(s.global_scaler == 0 || s.global_scaler >= 32);
    TEST_ASSERT_LESS_OR_EQUAL(31, s.irun);
    TEST_ASSERT_LESS_OR_EQUAL(s.irun, s.ihold);
    TEST_ASSERT_LESS_OR_EQUAL(2, s.range);
    // Never more than asked for, beyond rounding (one step of the smallest scale).
    TEST_ASSERT_LESS_OR_EQUAL(mA + 20, s.actual_rms_mA);
    if (mA >= 50 && mA <= 1690) TEST_ASSERT_INT_WITHIN(mA / 25 + 10, mA, s.actual_rms_mA);
  }
}

static void test_current_in_fixed_range() {
  // While moving the range is kept: a derated current is scaled inside the 3 A range.
  const CurrentSetting s = currentInRange(600, 50, 15000, 2);
  TEST_ASSERT_EQUAL(2, s.range);
  TEST_ASSERT_INT_WITHIN(1, 91, s.global_scaler);   // 600 / 1697 * 256
  TEST_ASSERT_INT_WITHIN(10, 600, s.actual_rms_mA);
  // A request above the range's full scale is clamped to it, never exceeded.
  const CurrentSetting c = currentInRange(1200, 50, 15000, 0);
  TEST_ASSERT_EQUAL(0, c.range);
  TEST_ASSERT_EQUAL(0, c.global_scaler);
  TEST_ASSERT_INT_WITHIN(3, 554, c.actual_rms_mA);
  // Same answer as currentFor when the range is the one it would pick.
  const CurrentSetting a = currentFor(1200, 50, 15000);
  const CurrentSetting b = currentInRange(1200, 50, 15000, a.range);
  TEST_ASSERT_EQUAL(a.global_scaler, b.global_scaler);
  TEST_ASSERT_EQUAL(a.irun, b.irun);
  TEST_ASSERT_EQUAL(a.ihold, b.ihold);
}

static void test_velocity_units() {
  // 1 rev/s = 51200 microsteps/s; reg = v * 2^24 / 12.5 MHz.
  TEST_ASSERT_INT_WITHIN(1, 68719, velocityToReg(51200.0));
  TEST_ASSERT_DOUBLE_WITHIN(1.0, 51200.0, regToVelocity(velocityToReg(51200.0)));
  TEST_ASSERT_EQUAL(velocityToReg(51200.0), velocityToReg(-51200.0));  // magnitude only
  TEST_ASSERT_EQUAL(0, velocityToReg(0));
  TEST_ASSERT_EQUAL(kVmaxLimit, velocityToReg(1e12));
  TEST_ASSERT_EQUAL(8388096, kVmaxLimit);  // TMC-API: TMC5240_MAX_VELOCITY
  // 3000 rpm, the largest speed the settings allow, fits in the register.
  TEST_ASSERT_LESS_THAN(kVmaxLimit, velocityToReg(3000.0 / 60 * board::kUstepsPerRev));
}

static void test_acceleration_units() {
  // 10 rev/s^2 = 512000 microsteps/s^2; reg = a * 2^41 / fclk^2 = a * 0.0140737.
  TEST_ASSERT_INT_WITHIN(1, 7206, accelToReg(512000.0));
  TEST_ASSERT_DOUBLE_WITHIN(100.0, 512000.0, regToAccel(accelToReg(512000.0)));
  TEST_ASSERT_EQUAL(1, accelToReg(0));       // never 0: D1/D2 must not be 0
  TEST_ASSERT_EQUAL(1, accelToReg(10.0));
  TEST_ASSERT_EQUAL(kAccLimit, accelToReg(1e15));
  // The largest acceleration the settings allow fits the register, even if the field
  // turned out to be 16 bits wide (the TMC-API masks say 18, one of its comments 16).
  size_t n = 0;
  const settings::Key* keys = settings::keys(&n);
  for (size_t i = 0; i < n; ++i) {
    if (keys[i].field == &settings::Settings::accel_rpm_s ||
        keys[i].field == &settings::Settings::decel_rpm_s) {
      TEST_ASSERT_LESS_THAN(65536, accelToReg(units::rpmToUstepsPerSec(keys[i].max)));
    }
  }
}

static void test_adc_scaling_matches_reset_defaults() {
  // TMC-API: OTW_OV_VTH resets to 0x0B920F25, "0xB92 equals 120 C", "default 38 V".
  TEST_ASSERT_EQUAL(1200, tempAdcTo_dC(0xB92));
  TEST_ASSERT_EQUAL_HEX32(0xB92, temp_C_toAdc(120));
  TEST_ASSERT_INT_WITHIN(500, 38000, supplyAdcTo_mV(0xF25));
  TEST_ASSERT_EQUAL_HEX32(0xF25, supply_mV_toAdc(supplyAdcTo_mV(0xF25)));
  TEST_ASSERT_EQUAL_HEX32(0x0B920F25, otwOvVth(supplyAdcTo_mV(0xF25), 120));
  // The threshold this firmware programs.
  TEST_ASSERT_INT_WITHIN(10, 23000, supplyAdcTo_mV(supply_mV_toAdc(23000)));
  TEST_ASSERT_INT_WITHIN(5, 250, tempAdcTo_dC(temp_C_toAdc(25)));
}

static void test_register_images_match_reset_defaults() {
  // TMC-API reset values: CHOPCONF 0x00410153, IHOLD_IRUN 0x00070A03.
  TEST_ASSERT_EQUAL_HEX32(0x00410153, chopconf(3, 5, 2, 2, 4, 0));
  TEST_ASSERT_EQUAL_HEX32(0x00070A03, iholdIrun(3, 10, 7, 0));
  TEST_ASSERT_EQUAL_HEX32(0x1F1F, iholdIrun(0xFF, 0xFF, 0, 0));  // fields are masked
  TEST_ASSERT_EQUAL(kVersionTmc5240, ioinVersion(0x40000010));
  TEST_ASSERT_EQUAL(21, drvCsActual(21u << 16));
}

static int findWrite(const RegWrite* seq, size_t n, uint8_t addr, size_t from = 0) {
  for (size_t i = from; i < n; ++i)
    if (seq[i].addr == addr) return static_cast<int>(i);
  return -1;
}

static void test_init_sequence() {
  InitParams p;
  p.current = currentFor(1200, 50, board::kTmcRref_ohm);
  p.xactual = -123456;
  p.vmax_reg = 68719;
  p.amax_reg = 7206;
  p.dmax_reg = 3000;
  RegWrite seq[40];
  const size_t n = buildInit(p, seq, 40);
  TEST_ASSERT_GREATER_THAN(10, n);
  TEST_ASSERT_EQUAL(0, buildInit(p, seq, 5));  // too small a buffer writes nothing

  for (size_t i = 0; i < n; ++i) TEST_ASSERT_LESS_THAN(0x80, seq[i].addr);

  // Flags are cleared first.
  TEST_ASSERT_EQUAL_HEX8(reg::GSTAT, seq[0].addr);
  TEST_ASSERT_EQUAL_HEX32(kGstatAll, seq[0].value);

  // The 3 A range is selected before the scaler and the run current.
  const int drv = findWrite(seq, n, reg::DRV_CONF);
  const int gs = findWrite(seq, n, reg::GLOBAL_SCALER);
  const int ir = findWrite(seq, n, reg::IHOLD_IRUN);
  TEST_ASSERT_TRUE(drv >= 0 && gs > drv && ir > gs);
  TEST_ASSERT_EQUAL(2, seq[drv].value & 3);
  TEST_ASSERT_EQUAL_HEX32(0x22, seq[drv].value);  // slope control keeps its reset value
  TEST_ASSERT_EQUAL(181, seq[gs].value);
  TEST_ASSERT_EQUAL(31, (seq[ir].value >> 8) & 0x1F);
  TEST_ASSERT_EQUAL(15, seq[ir].value & 0x1F);

  // DIAG0 reports errors, stays open drain; SpreadCycle unless asked otherwise.
  const int gc = findWrite(seq, n, reg::GCONF);
  TEST_ASSERT_TRUE(gc >= 0);
  TEST_ASSERT_TRUE(seq[gc].value & kGconfDiag0Error);
  TEST_ASSERT_FALSE(seq[gc].value & (kGconfDiag0PushPull | kGconfDiag1PushPull));
  TEST_ASSERT_FALSE(seq[gc].value & kGconfEnPwmMode);
  TEST_ASSERT_FALSE(seq[gc].value & kGconfShaft);

  const int cc = findWrite(seq, n, reg::CHOPCONF);
  TEST_ASSERT_TRUE(cc >= 0);
  TEST_ASSERT_NOT_EQUAL(0, seq[cc].value & 0xF);        // TOFF = 0 would disable the bridge
  TEST_ASSERT_EQUAL(0, (seq[cc].value >> 24) & 0xF);    // 256 microsteps

  // The overvoltage output trips at 23 V, not at the 38 V default.
  const int ov = findWrite(seq, n, reg::OTW_OV_VTH);
  TEST_ASSERT_TRUE(ov >= 0);
  TEST_ASSERT_INT_WITHIN(10, 23000, supplyAdcTo_mV(seq[ov].value & 0x1FFF));

  // Position is loaded in hold mode, target equals position, VMAX comes after both,
  // and the sequence ends in position mode: nothing can move during or after init.
  const int hold = findWrite(seq, n, reg::RAMPMODE);
  const int xa = findWrite(seq, n, reg::XACTUAL);
  const int xt = findWrite(seq, n, reg::XTARGET);
  const int vm = findWrite(seq, n, reg::VMAX);
  TEST_ASSERT_TRUE(hold >= 0 && xa > hold && xt > xa && vm > xt);
  TEST_ASSERT_EQUAL(kModeHold, seq[hold].value);
  TEST_ASSERT_EQUAL(-123456, static_cast<int32_t>(seq[xa].value));
  TEST_ASSERT_EQUAL_HEX32(seq[xa].value, seq[xt].value);
  TEST_ASSERT_EQUAL_HEX8(reg::RAMPMODE, seq[n - 1].addr);
  TEST_ASSERT_EQUAL(kModePosition, seq[n - 1].value);

  // Values the datasheet forbids to be 0 in positioning mode.
  for (uint8_t a : {reg::D1, reg::D2, reg::VSTOP, reg::DMAX, reg::AMAX}) {
    const int i = findWrite(seq, n, a);
    TEST_ASSERT_TRUE(i >= 0);
    TEST_ASSERT_NOT_EQUAL(0, seq[i].value);
  }
  TEST_ASSERT_EQUAL(3000, seq[findWrite(seq, n, reg::DMAX)].value);
  TEST_ASSERT_EQUAL(7206, seq[findWrite(seq, n, reg::AMAX)].value);
  // One-segment ramp: V1 = V2 = 0.
  TEST_ASSERT_EQUAL(0, seq[findWrite(seq, n, reg::V1)].value);
  TEST_ASSERT_EQUAL(0, seq[findWrite(seq, n, reg::V2)].value);
}

static void test_init_sequence_options_and_clamps() {
  InitParams p;
  p.current = currentFor(1200, 50, 15000);
  p.shaft = true;
  p.stealthchop = true;
  p.amax_reg = 0;          // would be illegal
  p.dmax_reg = 1 << 20;    // beyond the field
  p.vmax_reg = 1 << 24;
  RegWrite seq[40];
  const size_t n = buildInit(p, seq, 40);
  const int gc = findWrite(seq, n, reg::GCONF);
  TEST_ASSERT_TRUE(seq[gc].value & kGconfShaft);
  TEST_ASSERT_TRUE(seq[gc].value & kGconfEnPwmMode);
  TEST_ASSERT_EQUAL(1, seq[findWrite(seq, n, reg::AMAX)].value);
  TEST_ASSERT_EQUAL(kAccLimit, seq[findWrite(seq, n, reg::DMAX)].value);
  TEST_ASSERT_EQUAL(kAccLimit, seq[findWrite(seq, n, reg::D1)].value);
  TEST_ASSERT_EQUAL(kVmaxLimit, seq[findWrite(seq, n, reg::VMAX)].value);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_datagram_write);
  RUN_TEST(test_datagram_read_and_reply);
  RUN_TEST(test_sign_extension);
  RUN_TEST(test_full_scale_current);
  RUN_TEST(test_run_current_for_this_board);
  RUN_TEST(test_current_scaling_is_always_legal);
  RUN_TEST(test_current_in_fixed_range);
  RUN_TEST(test_velocity_units);
  RUN_TEST(test_acceleration_units);
  RUN_TEST(test_adc_scaling_matches_reset_defaults);
  RUN_TEST(test_register_images_match_reset_defaults);
  RUN_TEST(test_init_sequence);
  RUN_TEST(test_init_sequence_options_and_clamps);
  return UNITY_END();
}
