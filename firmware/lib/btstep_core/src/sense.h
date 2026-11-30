// Scaling of the ADC readings and classification of the OUT port CC lines.
#pragma once

#include <cstdint>

#include "board.h"

namespace sense {

// Voltage at the top of a VBUS_SNS / VMOT_SNS divider from the voltage at the ADC pin.
constexpr int32_t dividerInput_mV(int32_t pin_mV) {
  return static_cast<int32_t>(
      static_cast<int64_t>(pin_mV) *
      (board::kSenseDividerTop_ohm + board::kSenseDividerBottom_ohm) /
      board::kSenseDividerBottom_ohm);
}

constexpr int32_t dividerPin_mV(int32_t input_mV) {
  return static_cast<int32_t>(static_cast<int64_t>(input_mV) * board::kSenseDividerBottom_ohm /
                              (board::kSenseDividerTop_ohm + board::kSenseDividerBottom_ohm));
}

// What a source sees on a CC line it pulls up with the 3 A Rp
// (USB Type-C spec, source-side thresholds for the 3.0 A advertisement).
enum class CcState : uint8_t {
  Open,  // nothing attached: line sits at the pull-up voltage
  Rd,    // sink pull-down (5.1k): about 1.7 V with 4.7k to 3.3 V
  Ra,    // powered-cable pull-down (about 1k): below 0.8 V
};

constexpr int32_t kCcRaMax_mV = 800;
constexpr int32_t kCcRdMax_mV = 2600;

constexpr CcState classifyCc(int32_t mV) {
  return mV < kCcRaMax_mV ? CcState::Ra : (mV < kCcRdMax_mV ? CcState::Rd : CcState::Open);
}

// A sink is attached when exactly one CC line shows Rd. Rd on both lines is a debug
// accessory and Ra on both an audio accessory: neither may be given VBUS.
constexpr bool sinkAttached(CcState cc1, CcState cc2) {
  return (cc1 == CcState::Rd) != (cc2 == CcState::Rd);
}

}  // namespace sense
