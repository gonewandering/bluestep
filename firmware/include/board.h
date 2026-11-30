// BT-Step PCB v0.2: every GPIO and every board-level electrical constant.
//
// Source of truth: hardware/kicad/gen/netlist.json (ESP32 module U1), cross-checked
// against docs/spec.md section 7 on 2026-11-24. The two agree on every pin.
// Module pin numbers are given so a net can be traced on the schematic.
//
// This header is plain C++ with no ESP-IDF includes, so the host-side unit tests
// can use the same numbers as the firmware.
#pragma once

#include <cstdint>

namespace board {

// ---------------------------------------------------------------- GPIO map
// Power path
constexpr int kPinVbusSns   = 1;   // U1.5   ADC1_CH0  VBUS_IN through 100k/10k
constexpr int kPinVmotSns   = 2;   // U1.6   ADC1_CH1  VMOT through 100k/10k
constexpr int kPinOutCc1Sns = 4;   // U1.8   ADC1_CH3  OUT port CC1 through 10k
constexpr int kPinOutCc2Sns = 5;   // U1.9   ADC1_CH4  OUT port CC2 through 10k
constexpr int kPinI2cSda    = 9;   // U1.13  CH224Q SDA (pull-ups inside the CH224Q)
constexpr int kPinI2cScl    = 10;  // U1.14  CH224Q SCL
constexpr int kPinPdPgN     = 11;  // U1.15  CH224Q power-good, open drain, low = PD contract
constexpr int kPinVmotEn    = 12;  // U1.16  eFuse U6 EN, high = on. 100k pull-down (R9)
constexpr int kPinVmotFltN  = 13;  // U1.17  eFuse U6 fault, open drain, low = fault
constexpr int kPinOutEn     = 39;  // U1.35  eFuse U7 EN, high = on. 4.7k pull-down (R32);
                                   //        GPIO39 (MTCK) has a reset pull-up, see design review 1
constexpr int kPinOutFltN   = 44;  // U1.40  eFuse U7 fault, open drain. This is RXD0: UART0 must stay off

// TMC5240 (U2)
constexpr int kPinTmcOv     = 15;  // U1.19  overvoltage output, open drain
constexpr int kPinTmcDiag1  = 16;  // U1.20  open drain
constexpr int kPinTmcDiag0  = 17;  // U1.21  open drain
constexpr int kPinTmcDrvEnN = 18;  // U1.22  low = bridge on. 10k pull-up (R17)
constexpr int kPinTmcMiso   = 26;  // U1.26  TMC SDO
constexpr int kPinTmcMosi   = 47;  // U1.27  TMC SDI
constexpr int kPinTmcSck    = 33;  // U1.28
constexpr int kPinTmcCsN    = 34;  // U1.29  no pull-up on the board: drive high at boot
constexpr int kPinTmcSleepN = 48;  // U1.30  high = awake. Pull-down inside the TMC5240 (R21 not fitted).
                                   //        Must never be high while VMOT is off (pin limit is VS + 0.3 V)
constexpr int kPinAuxIn     = 21;  // U1.25  AUX connector J4 through 1k, 10k pull-up; also TMC5240 REFL. Input only

// MT6701 encoder (U3), SSI
constexpr int kPinEncCsN    = 36;  // U1.32
constexpr int kPinEncClk    = 37;  // U1.33
constexpr int kPinEncDo     = 38;  // U1.34

// User interface
constexpr int kPinBtnBoot   = 0;   // U1.4   SW1 to GND, internal pull-up. Strapping pin
constexpr int kPinLedR      = 40;  // U1.36  common-anode LED: low = on
constexpr int kPinLedG      = 41;  // U1.37
constexpr int kPinLedB      = 42;  // U1.38

// USB D-/D+ are GPIO19/20 (U1.23/24), owned by the USB-Serial-JTAG peripheral.
// Spare: GPIO 6, 7, 8, 14, 35. Not connected: 3, 45, 46 (strapping), 43 (TXD0).

// ADC1 channel numbers of the four sense pins (GPIO n is ADC1 channel n-1 on the ESP32-S3).
constexpr int kAdcChVbus   = 0;
constexpr int kAdcChVmot   = 1;
constexpr int kAdcChOutCc1 = 3;
constexpr int kAdcChOutCc2 = 4;

// Open-drain inputs with no resistor on the board: all need the internal pull-up.
constexpr int kOpenDrainInputs[] = {kPinTmcOv, kPinTmcDiag0, kPinTmcDiag1,
                                    kPinVmotFltN, kPinOutFltN, kPinPdPgN};

// ------------------------------------------------------- electrical constants
// VBUS_SNS and VMOT_SNS dividers: 100k (R5, R14) over 10k (R6, R15).
constexpr int32_t kSenseDividerTop_ohm    = 100000;
constexpr int32_t kSenseDividerBottom_ohm = 10000;

// OUT port: Rp 4.7k to 3.3 V on each CC line (R37, R38) advertises 3 A.
constexpr int32_t kOutRp_ohm   = 4700;
constexpr int32_t kRail3v3_mV  = 3300;

// eFuses (TPS259470): limits set by R13 / R36, lockout by 187k / 10k.
constexpr int32_t kVmotEfuseLimit_mA = 2500;
constexpr int32_t kOutEfuseLimit_mA  = 3000;
constexpr int32_t kEfuseOvlo_mV      = 23600;
// The eFuse output is recommended up to 23 V (28 V absolute maximum).
constexpr int32_t kVmotMax_mV        = 23000;

// VMOT bulk capacitance: C10 47 uF polymer plus ceramics that lose most of their
// value at 20 V bias. Use the polymer alone, derated by its 20 % tolerance.
constexpr int32_t kVmotCap_nF = 37600;

// TMC5240 current reference R16.
constexpr int32_t kTmcRref_ohm = 15000;

// CH224Q I2C address. The datasheet allows 0x22 or 0x23; the firmware probes both.
constexpr uint8_t kCh224qAddr    = 0x22;
constexpr uint8_t kCh224qAddrAlt = 0x23;
constexpr int32_t kI2cHz         = 100000;  // internal ~10k pull-ups only: stay at 100 kHz

// Motor: 17HS4401 class (docs/spec.md section 1 and 5).
constexpr int32_t kMotorFullStepsPerRev  = 200;
constexpr int32_t kMotorRated_mA         = 1700;  // per phase
constexpr int32_t kMotorRun_mA           = 1200;  // default RMS run current (70 % of rating)
constexpr int32_t kMotorR_mOhm_hot       = 1850;  // winding resistance, hot (power budget)
constexpr int32_t kMotorR_mOhm_cold      = 1500;  // winding resistance, cold (least braking loss)
constexpr int32_t kRotorInertia_gcm2     = 54;

// Microstepping: the TMC5240 ramp generator runs at its native 256 microsteps.
constexpr int32_t kMicrosteps       = 256;
constexpr int32_t kUstepsPerRev     = kMotorFullStepsPerRev * kMicrosteps;  // 51200
constexpr int32_t kEncoderCountsPerRev = 16384;                            // MT6701, 14 bit

}  // namespace board
