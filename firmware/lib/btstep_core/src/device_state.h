// Fault and warning codes shared by the state machines, the controller and the status report.
#pragma once

#include <cstdint>

namespace btstep {

// Latched faults. Any fault switches the bridge, the driver and the VMOT rail off
// and stays until the user sends "clear".
enum class FaultCode : uint8_t {
  None = 0,
  VmotEfuse,     // VMOT_FLTn low while the rail was enabled
  RailTimeout,   // VMOT did not come up after VMOT_EN
  RailLost,      // VMOT collapsed while VBUS was still present
  VbusLost,      // the 20 V supply went away while the motor rail was on
  VbusOver,      // VBUS above the allowed window
  DriverComm,    // TMC5240 did not answer on SPI, or a register read back wrong
  DriverReset,   // TMC5240 reported a reset while it was supposed to be configured
  DriverError,   // TMC5240 driver error: short, charge pump undervoltage
  OverTemp,      // TMC5240 overtemperature shutdown
  Overvoltage,   // VMOT reached the limit (braking energy), or TMC_OV asserted
  RegenTimeout,  // VMOT stayed high although deceleration was suspended
};

const char* faultName(FaultCode f);

// Non-latching conditions, reported as a bit mask.
namespace warn {
constexpr uint16_t kLostSteps      = 1u << 0;  // encoder and commanded position disagree
constexpr uint16_t kRegenLimited   = 1u << 1;  // deceleration was reduced because VMOT rose
constexpr uint16_t kCurrentDerated = 1u << 2;  // run current reduced to fit the supply budget
constexpr uint16_t kEncoderInvalid = 1u << 3;  // no valid MT6701 frame, or loss of track
constexpr uint16_t kMagnetField    = 1u << 4;  // MT6701 reports field too strong or too weak
constexpr uint16_t kOverTempWarn   = 1u << 5;  // TMC5240 overtemperature pre-warning
constexpr uint16_t kNoPdInfo       = 1u << 6;  // 20 V present but no PD contract: budget is assumed
constexpr uint16_t kOvUnverified   = 1u << 7;  // TMC_OV self-test failed: only the ADC guards VMOT
}  // namespace warn

}  // namespace btstep
