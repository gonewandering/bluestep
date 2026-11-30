// Braking model and guard (VMOT under 23 V), unit conversion and settings.
#include <unity.h>

#include <cmath>
#include <initializer_list>

#include "board.h"
#include "regen.h"
#include "settings.h"
#include "units.h"

void setUp() {}
void tearDown() {}

// ------------------------------------------------------------- decel model
static void test_decel_limit_worked_example() {
  // J = 1000 g cm^2, 1.2 A through 1.5 ohm twice = 4.32 W of loss, 37.6 uF from 20 to 22 V
  // holds 1.579 mJ, which is the kinetic energy at 5.62 rad/s.
  // From 5 rev/s (31.42 rad/s): a = 4.32 / (1e-4 * (31.42 - 5.62)) = 1675 rad/s^2
  // = 266.5 rev/s^2, halved by the safety factor.
  regen::Model m;
  TEST_ASSERT_DOUBLE_WITHIN(2.0, 133.3, regen::maxDecel_rps2(5.0, m));
  TEST_ASSERT_DOUBLE_WITHIN(2.0, 133.3, regen::maxDecel_rps2(-5.0, m));  // direction is irrelevant
}

static void test_decel_limit_trends() {
  regen::Model m;
  // Slow enough that the capacitor takes all the kinetic energy: no limit.
  TEST_ASSERT_TRUE(regen::maxDecel_rps2(0.5, m) >= regen::kNoLimit);
  TEST_ASSERT_TRUE(regen::maxDecel_rps2(0.0, m) >= regen::kNoLimit);

  // Faster means a lower limit.
  double prev = regen::kNoLimit;
  for (double v = 1.0; v <= 50.0; v += 1.0) {
    const double a = regen::maxDecel_rps2(v, m);
    TEST_ASSERT_TRUE(a <= prev);
    TEST_ASSERT_TRUE(a > 0);
    prev = a;
  }
  // More inertia means a lower limit.
  regen::Model heavy = m;
  heavy.inertia_gcm2 = 10000;
  TEST_ASSERT_TRUE(regen::maxDecel_rps2(5.0, heavy) < regen::maxDecel_rps2(5.0, m) / 5);
  // More motor current burns more braking power in the windings.
  regen::Model strong = m;
  strong.run_mA = 1700;
  TEST_ASSERT_TRUE(regen::maxDecel_rps2(5.0, strong) > regen::maxDecel_rps2(5.0, m));
  // A supply already at the limit leaves no room in the capacitor.
  regen::Model full = m;
  full.vbus_mV = 22000;
  TEST_ASSERT_TRUE(regen::maxDecel_rps2(5.0, full) < regen::maxDecel_rps2(5.0, m));
  TEST_ASSERT_TRUE(regen::maxDecel_rps2(5.0, full) > 0);
  // The bare rotor at a normal speed is not limited to anything a user would notice.
  regen::Model rotor = m;
  rotor.inertia_gcm2 = board::kRotorInertia_gcm2;
  TEST_ASSERT_TRUE(regen::maxDecel_rps2(5.0, rotor) > 1000.0);
}

// Simulates a constant deceleration to standstill and returns the peak VMOT in volts.
// The eFuse blocks reverse current, so the capacitor never falls below VBUS.
static double simulatePeakVolts(double speed_rps, double decel_rps2, const regen::Model& m) {
  constexpr double kTwoPi = 6.283185307179586;
  const double j = m.inertia_gcm2 * 1e-7;
  const double p_loss = 2.0 * (m.run_mA * 1e-3) * (m.run_mA * 1e-3) * m.motor_r_mOhm * 1e-3;
  const double c = m.cap_nF * 1e-9;
  const double v0 = m.vbus_mV * 1e-3;
  const double alpha = decel_rps2 * kTwoPi;
  double w = speed_rps * kTwoPi, e = 0, e_peak = 0;
  const double dt = 1e-6;
  while (w > 0) {
    e += (j * alpha * w - p_loss) * dt;
    if (e < 0) e = 0;
    if (e > e_peak) e_peak = e;
    w -= alpha * dt;
  }
  return std::sqrt(v0 * v0 + 2.0 * e_peak / c);
}

static void test_decel_limit_keeps_simulated_vmot_under_limit() {
  for (int32_t inertia : {200, 1000, 5000, 50000}) {
    for (double speed : {2.0, 5.0, 20.0, 50.0}) {
      regen::Model m;
      m.inertia_gcm2 = inertia;
      m.safety = 1.0;  // test the model itself, without the margin
      const double a = regen::maxDecel_rps2(speed, m);
      if (a >= regen::kNoLimit) {
        // Even an (almost) instant stop stays under the limit.
        TEST_ASSERT_TRUE(simulatePeakVolts(speed, 1e5, m) <= 22.01);
        continue;
      }
      // At the limit VMOT just reaches 22 V; 30 % more deceleration goes over it.
      TEST_ASSERT_DOUBLE_WITHIN(0.02, 22.0, simulatePeakVolts(speed, a, m));
      TEST_ASSERT_TRUE(simulatePeakVolts(speed, a * 1.3, m) > 22.02);
      // With the default safety factor there is real margin, well under 23 V.
      regen::Model d = m;
      d.safety = 0.5;
      TEST_ASSERT_TRUE(simulatePeakVolts(speed, regen::maxDecel_rps2(speed, d), d) < 21.0);
    }
  }
}

// -------------------------------------------------------------------- guard
static void test_guard_idle() {
  regen::Guard g;
  using A = regen::Guard::Action;
  TEST_ASSERT_TRUE(g.update(0, 20000, 20000, false, false) == A::None);
  TEST_ASSERT_TRUE(g.update(1, 20000, 20000, false, true) == A::None);
  TEST_ASSERT_TRUE(g.update(2, 21900, 20000, false, true) == A::None);
  // A high supply at standstill is the rail state machine's business, not braking.
  TEST_ASSERT_TRUE(g.update(3, 22200, 20000, false, false) == A::None);
  TEST_ASSERT_FALSE(g.limited());
  TEST_ASSERT_EQUAL(256, g.decelScale_q8());
}

static void test_guard_hold_and_resume_halves_deceleration() {
  regen::Guard g;
  using A = regen::Guard::Action;
  TEST_ASSERT_TRUE(g.update(10, 22000, 20000, false, true) == A::Hold);
  TEST_ASSERT_TRUE(g.holding());
  TEST_ASSERT_EQUAL(128, g.decelScale_q8());
  // Still high: keep holding, no repeated action.
  TEST_ASSERT_TRUE(g.update(11, 22300, 20000, false, true) == A::None);
  TEST_ASSERT_TRUE(g.update(12, 21600, 20000, false, true) == A::None);  // hysteresis
  TEST_ASSERT_TRUE(g.update(13, 21500, 20000, false, true) == A::Resume);
  TEST_ASSERT_FALSE(g.holding());
  TEST_ASSERT_TRUE(g.limited());

  // It happens again: halved again, down to the floor.
  TEST_ASSERT_TRUE(g.update(20, 22100, 20000, false, true) == A::Hold);
  TEST_ASSERT_EQUAL(64, g.decelScale_q8());
  TEST_ASSERT_TRUE(g.update(21, 21000, 20000, false, true) == A::Resume);
  for (uint32_t t = 30; t < 130; t += 10) {
    g.update(t, 22100, 20000, false, true);
    g.update(t + 1, 21000, 20000, false, true);
  }
  TEST_ASSERT_EQUAL(16, g.decelScale_q8());

  g.reset();
  TEST_ASSERT_EQUAL(256, g.decelScale_q8());
  TEST_ASSERT_FALSE(g.limited());
}

static void test_guard_hard_limit_and_ov_are_faults() {
  using A = regen::Guard::Action;
  {
    regen::Guard g;  // straight to 23 V
    TEST_ASSERT_TRUE(g.update(0, 23000, 20000, false, true) == A::Fault);
  }
  {
    regen::Guard g;  // keeps rising while holding
    TEST_ASSERT_TRUE(g.update(0, 22400, 20000, false, true) == A::Hold);
    TEST_ASSERT_TRUE(g.update(1, 22900, 20000, false, true) == A::None);
    TEST_ASSERT_TRUE(g.update(2, 23100, 20000, false, true) == A::Fault);
    TEST_ASSERT_FALSE(g.holding());
  }
  {
    regen::Guard g;  // TMC_OV is a fault whatever the ADC says, moving or not
    TEST_ASSERT_TRUE(g.update(0, 20000, 20000, true, false) == A::Fault);
    TEST_ASSERT_TRUE(g.update(1, 20000, 20000, true, true) == A::Fault);
  }
  // The hard limit is the eFuse's recommended maximum.
  TEST_ASSERT_EQUAL(23000, board::kVmotMax_mV);
}

static void test_guard_thresholds_follow_a_high_supply() {
  // A 20 V source may sit at 21 V and the ADC may read a few percent high. VMOT resting
  // at the supply voltage must never look like braking.
  regen::Guard g;
  using A = regen::Guard::Action;
  TEST_ASSERT_EQUAL(22000, g.softThreshold_mV(20000));
  TEST_ASSERT_EQUAL(22000, g.softThreshold_mV(21000));
  TEST_ASSERT_EQUAL(22600, g.softThreshold_mV(21600));
  TEST_ASSERT_EQUAL(22700, g.softThreshold_mV(22400));  // never closer than 0.3 V to the hard limit
  for (int32_t vbus : {19000, 20000, 21000, 21600, 22000, 22400}) {
    regen::Guard h;
    for (uint32_t t = 0; t < 1000; ++t)
      TEST_ASSERT_TRUE(h.update(t, vbus, vbus, false, true) == A::None);
  }
  // With the supply at 21.6 V: hold at 22.6 V, resume at 22.1 V, which VMOT can reach.
  TEST_ASSERT_TRUE(g.update(0, 22500, 21600, false, true) == A::None);
  TEST_ASSERT_TRUE(g.update(1, 22600, 21600, false, true) == A::Hold);
  TEST_ASSERT_TRUE(g.update(2, 22200, 21600, false, true) == A::None);
  TEST_ASSERT_TRUE(g.update(3, 22100, 21600, false, true) == A::Resume);
  // The hard limit does not move with the supply.
  TEST_ASSERT_TRUE(g.update(4, 23000, 22400, false, true) == A::Fault);
}

static void test_guard_hold_timeout() {
  regen::Guard g;
  using A = regen::Guard::Action;
  TEST_ASSERT_TRUE(g.update(1000, 22100, 20000, false, true) == A::Hold);
  for (uint32_t t = 1001; t < 1200; ++t)
    TEST_ASSERT_TRUE(g.update(t, 22100, 20000, false, true) == A::None);
  TEST_ASSERT_TRUE(g.update(1200, 22100, 20000, false, true) == A::Timeout);
  TEST_ASSERT_FALSE(g.holding());
}

// ----------------------------------------------------------- units, settings
static void test_units() {
  TEST_ASSERT_EQUAL(51200, board::kUstepsPerRev);
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 51200.0, units::degToUsteps(360.0));
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, -12800.0, units::degToUsteps(-90.0));
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 90.0, units::ustepsToDeg(12800.0));
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 51200.0, units::rpmToUstepsPerSec(60.0));
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 300.0, units::ustepsPerSecToRpm(units::rpmToUstepsPerSec(300.0)));
  // The largest position a command accepts fits XACTUAL with room to spare.
  TEST_ASSERT_TRUE(units::degToUsteps(units::kMaxPosition_deg) < 2147483647.0 / 2);
}

static void test_settings() {
  settings::Settings s;
  TEST_ASSERT_EQUAL(1200, s.run_mA);   // 70 % of the motor rating (spec section 5)
  TEST_ASSERT_EQUAL(50, s.hold_pct);
  TEST_ASSERT_EQUAL(1, s.enc_dir);
  TEST_ASSERT_EQUAL(0, s.budget_mA);

  using R = settings::SetResult;
  TEST_ASSERT_TRUE(settings::set(s, "current", 900) == R::Ok);
  TEST_ASSERT_EQUAL(900, s.run_mA);
  TEST_ASSERT_TRUE(settings::set(s, "current", 100) == R::OutOfRange);
  TEST_ASSERT_TRUE(settings::set(s, "current", 1701) == R::OutOfRange);  // above the motor rating
  TEST_ASSERT_TRUE(settings::set(s, "current", 900.5) == R::NotInteger);
  TEST_ASSERT_EQUAL(900, s.run_mA);
  TEST_ASSERT_TRUE(settings::set(s, "nonsense", 1) == R::UnknownKey);
  TEST_ASSERT_TRUE(settings::set(s, "encdir", -1) == R::Ok);
  TEST_ASSERT_TRUE(settings::set(s, "encdir", 0) == R::OutOfRange);
  TEST_ASSERT_EQUAL(-1, s.enc_dir);
  TEST_ASSERT_TRUE(settings::set(s, "inertia", 10) == R::OutOfRange);    // less than the rotor itself
  TEST_ASSERT_TRUE(settings::set(s, "budget", 3001) == R::OutOfRange);
  TEST_ASSERT_TRUE(settings::set(s, "vmax", 3000) == R::Ok);
  TEST_ASSERT_TRUE(settings::set(s, "decel", 5001) == R::OutOfRange);

  int32_t v = 0;
  TEST_ASSERT_TRUE(settings::get(s, "vmax", &v));
  TEST_ASSERT_EQUAL(3000, v);
  TEST_ASSERT_FALSE(settings::get(s, "nope", &v));

  // Every key has sane limits and its default lies inside them.
  size_t n = 0;
  const settings::Key* keys = settings::keys(&n);
  TEST_ASSERT_GREATER_THAN(5, n);
  const settings::Settings defaults;
  for (size_t i = 0; i < n; ++i) {
    TEST_ASSERT_TRUE(keys[i].min <= keys[i].max);
    const int32_t d = defaults.*(keys[i].field);
    TEST_ASSERT_TRUE_MESSAGE(d >= keys[i].min && d <= keys[i].max, keys[i].name);
    TEST_ASSERT_TRUE(settings::find(keys[i].name) == &keys[i]);
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_decel_limit_worked_example);
  RUN_TEST(test_decel_limit_trends);
  RUN_TEST(test_decel_limit_keeps_simulated_vmot_under_limit);
  RUN_TEST(test_guard_idle);
  RUN_TEST(test_guard_hold_and_resume_halves_deceleration);
  RUN_TEST(test_guard_hard_limit_and_ov_are_faults);
  RUN_TEST(test_guard_thresholds_follow_a_high_supply);
  RUN_TEST(test_guard_hold_timeout);
  RUN_TEST(test_units);
  RUN_TEST(test_settings);
  return UNITY_END();
}
