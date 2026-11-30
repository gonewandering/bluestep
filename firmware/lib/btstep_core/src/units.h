// User units (degrees, rpm, rpm/s) to and from ramp generator units (microsteps).
#pragma once

#include <cstdint>

#include "board.h"

namespace units {

constexpr double kUstepsPerDeg = board::kUstepsPerRev / 360.0;
constexpr double kUstepsPerSecPerRpm = board::kUstepsPerRev / 60.0;

constexpr double degToUsteps(double deg) { return deg * kUstepsPerDeg; }
constexpr double ustepsToDeg(double usteps) { return usteps / kUstepsPerDeg; }
constexpr double rpmToUstepsPerSec(double rpm) { return rpm * kUstepsPerSecPerRpm; }
constexpr double ustepsPerSecToRpm(double v) { return v / kUstepsPerSecPerRpm; }

// Positions the 32-bit XACTUAL register can hold, with margin (about +-13 000 turns).
constexpr double kMaxPosition_deg = 5.0e6;

}  // namespace units
