// TMC5240 register map, SPI datagram coding, unit conversion and the register image
// written after every wake-up.
//
// Sources:
//   - Register addresses, field masks and reset defaults: Analog Devices TMC-API,
//     tmc/ic/TMC5240/TMC5240_HW_Abstraction.h and TMC5240.h (read 2026-11-24).
//   - Full-scale current constants: docs/design-review.md rule 4 (15k -> 2.4 A peak in
//     the 3 A range, 0.55 A RMS in the default range), i.e. KIFS = 11.75 / 24 / 36 A*kOhm.
//   - ADC scaling: fixed by the reset defaults quoted in the TMC-API header
//     (0xB92 = 120 C, 0xF25 = 38 V).
//   - Ramp unit formulas: TMC5xxx family formulas with the 12.5 MHz internal clock.
//     The TMC5240 datasheet could not be fetched to confirm them; bring-up step 5 in
//     README.md checks them against the encoder.
#pragma once

#include <cstddef>
#include <cstdint>

namespace tmc5240 {

// ------------------------------------------------------------------ registers
namespace reg {
constexpr uint8_t GCONF = 0x00, GSTAT = 0x01, IOIN = 0x04, DRV_CONF = 0x0A, GLOBAL_SCALER = 0x0B;
constexpr uint8_t IHOLD_IRUN = 0x10, TPOWERDOWN = 0x11, TSTEP = 0x12, TPWMTHRS = 0x13,
                  TCOOLTHRS = 0x14, THIGH = 0x15;
constexpr uint8_t RAMPMODE = 0x20, XACTUAL = 0x21, VACTUAL = 0x22, VSTART = 0x23, A1 = 0x24,
                  V1 = 0x25, AMAX = 0x26, VMAX = 0x27, DMAX = 0x28, TVMAX = 0x29, D1 = 0x2A,
                  VSTOP = 0x2B, TZEROWAIT = 0x2C, XTARGET = 0x2D, V2 = 0x2E, A2 = 0x2F, D2 = 0x30;
constexpr uint8_t SW_MODE = 0x34, RAMP_STAT = 0x35;
constexpr uint8_t ADC_VSUPPLY_AIN = 0x50, ADC_TEMP = 0x51, OTW_OV_VTH = 0x52;
constexpr uint8_t CHOPCONF = 0x6C, COOLCONF = 0x6D, DRV_STATUS = 0x6F, PWMCONF = 0x70;
}  // namespace reg

// GCONF
constexpr uint32_t kGconfFastStandstill = 1u << 1;
constexpr uint32_t kGconfEnPwmMode      = 1u << 2;   // StealthChop
constexpr uint32_t kGconfMultistepFilt  = 1u << 3;   // set at reset
constexpr uint32_t kGconfShaft          = 1u << 4;   // invert motor direction
constexpr uint32_t kGconfDiag0Error     = 1u << 5;
constexpr uint32_t kGconfDiag0Otpw      = 1u << 6;
constexpr uint32_t kGconfDiag0PushPull  = 1u << 12;  // leave 0: DIAG0 is wired open drain
constexpr uint32_t kGconfDiag1PushPull  = 1u << 13;

// GSTAT (flags are cleared by writing 1)
constexpr uint32_t kGstatReset         = 1u << 0;
constexpr uint32_t kGstatDrvErr        = 1u << 1;
constexpr uint32_t kGstatUvCp          = 1u << 2;
constexpr uint32_t kGstatRegisterReset = 1u << 3;
constexpr uint32_t kGstatVmUvlo        = 1u << 4;
constexpr uint32_t kGstatAll           = 0x1F;

// IOIN
constexpr uint32_t kIoinDrvEnn     = 1u << 4;
constexpr uint32_t kIoinExtResDet  = 1u << 13;
constexpr uint32_t kIoinAdcErr     = 1u << 15;
constexpr uint8_t  kVersionTmc5240 = 0x40;
constexpr uint8_t ioinVersion(uint32_t ioin) { return static_cast<uint8_t>(ioin >> 24); }

// RAMPMODE
constexpr uint32_t kModePosition = 0, kModeVelPos = 1, kModeVelNeg = 2, kModeHold = 3;

// RAMP_STAT
constexpr uint32_t kRampEventStopL      = 1u << 4;
constexpr uint32_t kRampEventStopR      = 1u << 5;
constexpr uint32_t kRampEventStopSg     = 1u << 6;
constexpr uint32_t kRampEventPosReached = 1u << 7;
constexpr uint32_t kRampVelocityReached = 1u << 8;
constexpr uint32_t kRampPositionReached = 1u << 9;
constexpr uint32_t kRampVzero           = 1u << 10;
constexpr uint32_t kRampEventsW1C = kRampEventStopL | kRampEventStopR | kRampEventStopSg |
                                    kRampEventPosReached | (1u << 2) | (1u << 3) | (1u << 12);

// DRV_STATUS
constexpr uint32_t kDrvS2vsa = 1u << 12, kDrvS2vsb = 1u << 13, kDrvStealth = 1u << 14;
constexpr uint32_t kDrvOt = 1u << 25, kDrvOtpw = 1u << 26, kDrvS2ga = 1u << 27,
                   kDrvS2gb = 1u << 28, kDrvOla = 1u << 29, kDrvOlb = 1u << 30,
                   kDrvStst = 1u << 31;
constexpr uint32_t kDrvShortMask = kDrvS2vsa | kDrvS2vsb | kDrvS2ga | kDrvS2gb;
constexpr uint8_t drvCsActual(uint32_t drv_status) {
  return static_cast<uint8_t>((drv_status >> 16) & 0x1F);
}

// Status byte returned as the first byte of every SPI reply.
constexpr uint8_t kSpiResetFlag = 1u << 0, kSpiDriverError = 1u << 1, kSpiSg2 = 1u << 2,
                  kSpiStandstill = 1u << 3, kSpiVelocityReached = 1u << 4,
                  kSpiPositionReached = 1u << 5, kSpiStopL = 1u << 6, kSpiStopR = 1u << 7;

// Value limits (field widths from the TMC-API masks).
constexpr int32_t kVmaxLimit = (1 << 23) - 512;
constexpr int32_t kAccLimit  = (1 << 18) - 1;

// ------------------------------------------------------------- SPI datagrams
// 40 bits, MSB first, SPI mode 3. Byte 0 is the address with bit 7 set for a write.
// The reply to a read arrives in the following datagram.
struct Datagram { uint8_t b[5]; };
struct Reply { uint8_t status; uint32_t data; };

Datagram encodeWrite(uint8_t addr, uint32_t value);
Datagram encodeRead(uint8_t addr);
Reply decodeReply(const uint8_t b[5]);

// XACTUAL / XTARGET are 32-bit two's complement; VACTUAL is 24-bit two's complement.
constexpr int32_t signExtend24(uint32_t v) {
  return static_cast<int32_t>((v & 0xFFFFFF) ^ 0x800000) - 0x800000;
}

// ------------------------------------------------------------ motor current
// Full-scale peak current of a CURRENT_RANGE code with the given IREF resistor.
int32_t fullScalePeak_mA(uint8_t range, int32_t rref_ohm);

struct CurrentSetting {
  uint8_t range = 0;          // DRV_CONF.CURRENT_RANGE
  uint8_t global_scaler = 0;  // GLOBAL_SCALER register value (0 means 256/256)
  uint8_t irun = 0;           // IHOLD_IRUN.IRUN (current scale, n+1 / 32)
  uint8_t ihold = 0;
  int32_t actual_rms_mA = 0;  // what these values give
};

// Register values for a run current. The lowest range that reaches the current is
// chosen (the TMC-API notes ask for the lowest fitting range), IRUN stays at 31 and
// GLOBAL_SCALER does the scaling. With R16 = 15k, 1200 mA RMS selects the 3 A range
// and GLOBAL_SCALER 181 (71 %), as docs/design-review.md rule 4 asks.
// The result is clamped to what the IREF resistor allows.
CurrentSetting currentFor(int32_t rms_mA, int32_t hold_percent, int32_t rref_ohm);
// The same for a given range (used when the range must not change, i.e. while moving).
// The current is clamped to that range's full scale.
CurrentSetting currentInRange(int32_t rms_mA, int32_t hold_percent, int32_t rref_ohm,
                              uint8_t range);

// ------------------------------------------------------------------- units
constexpr double kFclk_Hz = 12.5e6;  // internal oscillator; the CLK pin is grounded

// Velocity registers: microsteps/s = reg * fCLK / 2^24.
int32_t velocityToReg(double usteps_per_s);  // magnitude, clamped to the register range
double  regToVelocity(int32_t reg);
// Acceleration registers: microsteps/s^2 = reg * fCLK^2 / 2^41.
int32_t accelToReg(double usteps_per_s2);    // clamped to 1..kAccLimit
double  regToAccel(int32_t reg);

// ADC_VSUPPLY: 9.732 mV per LSB. ADC_TEMP: (adc - 2038) / 7.7 degrees C.
int32_t supplyAdcTo_mV(uint32_t adc);
uint32_t supply_mV_toAdc(int32_t mV);
int32_t tempAdcTo_dC(uint32_t adc);          // tenths of a degree C
uint32_t temp_C_toAdc(int32_t deg_c);

// --------------------------------------------------------- register images
uint32_t chopconf(uint8_t toff, uint8_t hstrt, uint8_t hend, uint8_t tbl, uint8_t tpfd,
                  uint8_t mres);
uint32_t iholdIrun(uint8_t ihold, uint8_t irun, uint8_t iholddelay, uint8_t irundelay);
uint32_t otwOvVth(int32_t ov_mV, int32_t otpw_C);

struct InitParams {
  CurrentSetting current;
  bool    shaft = false;        // invert direction
  bool    stealthchop = false;  // false: SpreadCycle only (predictable current from the first step)
  int32_t ov_threshold_mV = 23000;
  int32_t otpw_C = 120;
  int32_t xactual = 0;          // position the driver starts at
  int32_t vmax_reg = 0;
  int32_t amax_reg = 1;
  int32_t dmax_reg = 1;
};

struct RegWrite { uint8_t addr; uint32_t value; };

// The writes that configure a freshly woken TMC5240, in order. The driver is left in
// position mode with XTARGET = XACTUAL, so nothing moves. Returns the number of
// entries (0 if max is too small).
size_t buildInit(const InitParams& p, RegWrite* out, size_t max);

}  // namespace tmc5240
