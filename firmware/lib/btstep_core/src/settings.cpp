#include "settings.h"

#include <cmath>
#include <cstring>

namespace settings {

static const Key kKeys[] = {
    // The 15k IREF resistor caps the current at 1697 mA RMS; the motor is rated 1700 mA.
    {"current",  &Settings::run_mA,       200, board::kMotorRated_mA, "mA rms"},
    {"hold",     &Settings::hold_pct,     0,   100,   "% of run current"},
    {"vmax",     &Settings::vmax_rpm,     1,   3000,  "rpm"},
    // 5000 rpm/s is register value 60048: inside 16 bits, in case the TMC5240's
    // acceleration fields are narrower than the 18 bits the TMC-API masks show.
    {"accel",    &Settings::accel_rpm_s,  1,   5000,  "rpm/s"},
    {"decel",    &Settings::decel_rpm_s,  1,   5000,  "rpm/s"},
    {"inertia",  &Settings::inertia_gcm2, board::kRotorInertia_gcm2, 1000000, "g cm^2, rotor + load"},
    {"encdir",   &Settings::enc_dir,      -1,  1,     "+1 or -1"},
    {"shaft",    &Settings::shaft,        0,   1,     "1 = reverse motor direction"},
    {"budget",   &Settings::budget_mA,    0,   3000,  "mA at 20 V, 0 = from PD source"},
    {"chain",    &Settings::chain_units,  1,   8,     "units downstream of OUT"},
    {"stealth",  &Settings::stealth,      0,   1,     "1 = StealthChop"},
};

const Key* keys(size_t* count) {
  if (count) *count = sizeof(kKeys) / sizeof(kKeys[0]);
  return kKeys;
}

const Key* find(const char* name) {
  if (!name) return nullptr;
  for (const Key& k : kKeys)
    if (std::strcmp(k.name, name) == 0) return &k;
  return nullptr;
}

SetResult set(Settings& s, const char* name, double value) {
  const Key* k = find(name);
  if (!k) return SetResult::UnknownKey;
  if (!std::isfinite(value) || value != std::floor(value)) return SetResult::NotInteger;
  if (value < k->min || value > k->max) return SetResult::OutOfRange;
  const int32_t v = static_cast<int32_t>(value);
  if (k->field == &Settings::enc_dir && v == 0) return SetResult::OutOfRange;
  s.*(k->field) = v;
  return SetResult::Ok;
}

bool get(const Settings& s, const char* name, int32_t* value) {
  const Key* k = find(name);
  if (!k) return false;
  if (value) *value = s.*(k->field);
  return true;
}

}  // namespace settings
