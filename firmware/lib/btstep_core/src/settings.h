// User settings: defaults, limits and the "set <key> <value>" table.
#pragma once

#include <cstddef>
#include <cstdint>

#include "board.h"

namespace settings {

struct Settings {
  int32_t run_mA       = board::kMotorRun_mA;  // RMS run current
  int32_t hold_pct     = 50;     // standstill current, percent of run current
  int32_t vmax_rpm     = 300;    // speed limit for moves, and the largest "vel"
  int32_t accel_rpm_s  = 600;
  int32_t decel_rpm_s  = 600;    // requested; the braking model may lower it
  int32_t inertia_gcm2 = 1000;   // rotor + load, for the braking model
  int32_t enc_dir      = 1;      // +1 / -1: encoder count direction relative to the motor
  int32_t shaft        = 0;      // 1: invert motor direction (TMC5240 shaft bit)
  int32_t budget_mA    = 0;      // supply current override; 0 = use the PD source's value
  int32_t chain_units  = 1;      // units downstream of the OUT port to reserve power for
  int32_t stealth      = 0;      // 1: StealthChop instead of SpreadCycle
};

struct Key {
  const char* name;
  int32_t Settings::* field;
  int32_t min;
  int32_t max;
  const char* unit;
};

const Key* keys(size_t* count);
const Key* find(const char* name);

enum class SetResult : uint8_t { Ok, UnknownKey, OutOfRange, NotInteger };

SetResult set(Settings& s, const char* name, double value);
bool get(const Settings& s, const char* name, int32_t* value);

}  // namespace settings
