// Supply sensing, CC classification, power budget and CH224Q decoding.
#include <unity.h>

#include "board.h"
#include "ch224q.h"
#include "power_budget.h"
#include "sense.h"

void setUp() {}
void tearDown() {}

// ------------------------------------------------------------------- sense
static void test_divider_matches_design_review() {
  // "The ADC dividers give 1.91 V at 21 V."
  TEST_ASSERT_INT_WITHIN(2, 1909, sense::dividerPin_mV(21000));
  TEST_ASSERT_INT_WITHIN(15, 21000, sense::dividerInput_mV(1909));
  TEST_ASSERT_EQUAL(0, sense::dividerInput_mV(0));
  // 20 V and the eFuse lockout are inside the ADC's 12 dB range (about 3.1 V).
  TEST_ASSERT_LESS_THAN(3000, sense::dividerPin_mV(board::kEfuseOvlo_mV));
}

static void test_cc_classification_from_board_resistors() {
  using sense::CcState;
  // Rp 4.7k to 3.3 V against the three things a CC line can see.
  const int32_t rd = board::kRail3v3_mV * 5100 / (board::kOutRp_ohm + 5100);  // 1717 mV
  const int32_t ra = board::kRail3v3_mV * 1000 / (board::kOutRp_ohm + 1000);  // 579 mV
  TEST_ASSERT_INT_WITHIN(5, 1717, rd);
  TEST_ASSERT_TRUE(sense::classifyCc(rd) == CcState::Rd);
  TEST_ASSERT_TRUE(sense::classifyCc(ra) == CcState::Ra);
  TEST_ASSERT_TRUE(sense::classifyCc(board::kRail3v3_mV) == CcState::Open);
  // Type-C source thresholds for the 3 A advertisement: 0.8 V and 2.6 V.
  TEST_ASSERT_TRUE(sense::classifyCc(799) == CcState::Ra);
  TEST_ASSERT_TRUE(sense::classifyCc(800) == CcState::Rd);
  TEST_ASSERT_TRUE(sense::classifyCc(2599) == CcState::Rd);
  TEST_ASSERT_TRUE(sense::classifyCc(2600) == CcState::Open);
  TEST_ASSERT_TRUE(sense::classifyCc(0) == CcState::Ra);
}

static void test_sink_attached_needs_exactly_one_rd() {
  using sense::CcState;
  TEST_ASSERT_TRUE(sense::sinkAttached(CcState::Rd, CcState::Open));
  TEST_ASSERT_TRUE(sense::sinkAttached(CcState::Open, CcState::Rd));
  TEST_ASSERT_TRUE(sense::sinkAttached(CcState::Rd, CcState::Ra));   // powered cable
  TEST_ASSERT_FALSE(sense::sinkAttached(CcState::Open, CcState::Open));
  TEST_ASSERT_FALSE(sense::sinkAttached(CcState::Rd, CcState::Rd));  // debug accessory
  TEST_ASSERT_FALSE(sense::sinkAttached(CcState::Ra, CcState::Ra));  // audio accessory
  TEST_ASSERT_FALSE(sense::sinkAttached(CcState::Ra, CcState::Open));
}

// ------------------------------------------------------------------ budget
static void test_unit_input_matches_spec_table() {
  // docs/spec.md section 5: worst case 5.3 + 1 + 1.9 + 5 W = about 13 W / 0.65 A at 20 V.
  TEST_ASSERT_EQUAL(1900, power::unitInput_mW(0));
  TEST_ASSERT_EQUAL(1900 + 5328 + 6000, power::unitInput_mW(1200));
  TEST_ASSERT_INT_WITHIN(20, 655, power::unitInput_mA(1200, 20000));
  TEST_ASSERT_EQUAL(95, power::unitInput_mA(0, 20000));
  // Lower supply voltage means more current for the same power.
  TEST_ASSERT_GREATER_THAN(power::unitInput_mA(1200, 20000), power::unitInput_mA(1200, 18000));
  // More motor current always costs more.
  int32_t prev = 0;
  for (int32_t i = 0; i <= 1700; i += 50) {
    const int32_t now = power::unitInput_mW(i);
    TEST_ASSERT_GREATER_OR_EQUAL(prev, now);
    prev = now;
  }
}

static void test_source_budget() {
  TEST_ASSERT_EQUAL(3000, power::sourceBudget_mA(true, 3000, 0));
  TEST_ASSERT_EQUAL(3000, power::sourceBudget_mA(true, 5000, 0));     // cable / eFuse limit
  TEST_ASSERT_EQUAL(1500, power::sourceBudget_mA(true, 1500, 0));
  TEST_ASSERT_EQUAL(1000, power::sourceBudget_mA(true, 1500, 1000));  // override can only lower PD
  TEST_ASSERT_EQUAL(1500, power::sourceBudget_mA(true, 1500, 2500));
  TEST_ASSERT_EQUAL(1000, power::sourceBudget_mA(false, 0, 0));       // chained unit, nothing known
  TEST_ASSERT_EQUAL(1000, power::sourceBudget_mA(false, 3000, 0));    // current is invalid without PD
  TEST_ASSERT_EQUAL(2000, power::sourceBudget_mA(false, 0, 2000));    // app told a chained unit
  TEST_ASSERT_EQUAL(3000, power::sourceBudget_mA(false, 0, 5000));
  TEST_ASSERT_EQUAL(1000, power::sourceBudget_mA(true, 0, 0));        // PD flag but no current read
}

static void test_max_motor_current() {
  TEST_ASSERT_EQUAL(1200, power::maxMotorCurrent_mA(3000, 20000, 1200));
  TEST_ASSERT_EQUAL(1200, power::maxMotorCurrent_mA(700, 20000, 1200));
  // 400 mA at 20 V: solving 1900 + 0.0037 I^2 + 5 I = 8000 gives about 775 mA.
  const int32_t i = power::maxMotorCurrent_mA(400, 20000, 1200);
  TEST_ASSERT_INT_WITHIN(15, 775, i);
  TEST_ASSERT_LESS_OR_EQUAL(400, power::unitInput_mA(i, 20000));
  TEST_ASSERT_GREATER_THAN(400, power::unitInput_mA(i + 1, 20000));
  // Not even the minimum useful current fits.
  TEST_ASSERT_EQUAL(0, power::maxMotorCurrent_mA(100, 20000, 1200));
  TEST_ASSERT_EQUAL(0, power::maxMotorCurrent_mA(0, 20000, 1200));
  TEST_ASSERT_EQUAL(0, power::maxMotorCurrent_mA(3000, 20000, 0));
  // The result never exceeds the request or the available current.
  for (int32_t avail = 0; avail <= 3000; avail += 37) {
    const int32_t r = power::maxMotorCurrent_mA(avail, 19000, 1500);
    TEST_ASSERT_LESS_OR_EQUAL(1500, r);
    if (r > 0) TEST_ASSERT_LESS_OR_EQUAL(avail, power::unitInput_mA(r, 19000));
  }
}

static void test_allocate_out_off() {
  power::BudgetInputs in;
  in.vbus_mV = 20000;
  in.motor_request_mA = 1200;

  in.budget_mA = 3000;  // 60 W head unit
  power::Allocation a = power::allocate(in);
  TEST_ASSERT_EQUAL(1200, a.motor_limit_mA);
  TEST_ASSERT_FALSE(a.motor_derated);
  TEST_ASSERT_TRUE(a.out_allowed);
  TEST_ASSERT_EQUAL(650, a.out_reserve_mA);
  TEST_ASSERT_EQUAL(3000 - a.own_mA, a.headroom_mA);

  in.budget_mA = 1000;  // room for the motor, not for a second unit
  a = power::allocate(in);
  TEST_ASSERT_EQUAL(1200, a.motor_limit_mA);
  TEST_ASSERT_FALSE(a.out_allowed);

  in.budget_mA = 1500;  // 30 W: one downstream unit fits, two do not
  TEST_ASSERT_TRUE(power::allocate(in).out_allowed);
  in.chain_units = 2;
  TEST_ASSERT_FALSE(power::allocate(in).out_allowed);
  in.chain_units = 1;

  in.budget_mA = 400;   // motor derated; OUT must not be offered on top of that
  a = power::allocate(in);
  TEST_ASSERT_TRUE(a.motor_derated);
  TEST_ASSERT_GREATER_THAN(0, a.motor_limit_mA);
  TEST_ASSERT_FALSE(a.out_allowed);
  TEST_ASSERT_LESS_OR_EQUAL(400, a.own_mA);
}

static void test_allocate_out_on_protects_downstream() {
  power::BudgetInputs in;
  in.vbus_mV = 20000;
  in.motor_request_mA = 1200;
  in.out_on = true;

  in.budget_mA = 3000;
  power::Allocation a = power::allocate(in);
  TEST_ASSERT_TRUE(a.out_allowed);
  TEST_ASSERT_EQUAL(1200, a.motor_limit_mA);
  TEST_ASSERT_EQUAL(3000 - a.own_mA - 650, a.headroom_mA);

  // The source drops to 1 A: the motor is derated, the downstream unit keeps its share.
  in.budget_mA = 1000;
  a = power::allocate(in);
  TEST_ASSERT_TRUE(a.out_allowed);
  TEST_ASSERT_TRUE(a.motor_derated);
  TEST_ASSERT_LESS_OR_EQUAL(1000 - 650, a.own_mA);
  TEST_ASSERT_GREATER_OR_EQUAL(0, a.headroom_mA);

  // Not even logic + reserve fit: OUT has to go, and the motor gets the budget back.
  in.budget_mA = 700;
  a = power::allocate(in);
  TEST_ASSERT_FALSE(a.out_allowed);
  TEST_ASSERT_EQUAL(1200, a.motor_limit_mA);

  // Own input plus the reserve never exceeds the budget while OUT stays on.
  for (int32_t b = 0; b <= 3000; b += 50) {
    in.budget_mA = b;
    a = power::allocate(in);
    if (a.out_allowed) TEST_ASSERT_LESS_OR_EQUAL(b, a.own_mA + a.out_reserve_mA);
  }
}

// ------------------------------------------------------------------ CH224Q
static void test_ch224q_status_and_current() {
  ch224q::Status s = ch224q::decodeStatus(0x08);
  TEST_ASSERT_TRUE(s.pd);
  TEST_ASSERT_FALSE(s.bc);
  TEST_ASSERT_FALSE(s.epr_active);
  s = ch224q::decodeStatus(0x01);
  TEST_ASSERT_TRUE(s.bc);
  TEST_ASSERT_FALSE(s.pd);
  s = ch224q::decodeStatus(0x78);
  TEST_ASSERT_TRUE(s.pd && s.epr_active && s.epr_exists && s.avs_exists);
  // "50 mA units"
  TEST_ASSERT_EQUAL(3000, ch224q::decodeCurrent_mA(60));
  TEST_ASSERT_EQUAL(3250, ch224q::decodeCurrent_mA(65));
  TEST_ASSERT_EQUAL(5000, ch224q::decodeCurrent_mA(100));
}

static uint32_t fixedPdo(int32_t mV, int32_t mA, uint32_t flags = 0) {
  return flags | (static_cast<uint32_t>(mV / 50) << 10) | static_cast<uint32_t>(mA / 10);
}

static void put32(uint8_t* p, uint32_t w) {
  p[0] = w & 0xFF; p[1] = (w >> 8) & 0xFF; p[2] = (w >> 16) & 0xFF; p[3] = (w >> 24) & 0xFF;
}

static void test_ch224q_source_caps() {
  // A 65 W charger: 5 V 3 A, 9 V 3 A, 15 V 3 A, 20 V 3.25 A. The first PDO carries flag bits.
  const uint32_t pdos[] = {fixedPdo(5000, 3000, 0x0A000000), fixedPdo(9000, 3000),
                           fixedPdo(15000, 3000), fixedPdo(20000, 3250)};
  ch224q::Pdo out[7];

  uint8_t with_header[ch224q::kSrcCapLen] = {0};
  with_header[0] = 0xA1;
  with_header[1] = 0x41;  // header: 4 data objects, Source_Capabilities
  for (int i = 0; i < 4; ++i) put32(with_header + 2 + 4 * i, pdos[i]);
  TEST_ASSERT_EQUAL(4, ch224q::decodeSourceCaps(with_header, sizeof(with_header), out, 7));
  TEST_ASSERT_TRUE(out[0].fixed);
  TEST_ASSERT_EQUAL(5000, out[0].mV);
  TEST_ASSERT_EQUAL(3000, out[0].mA);
  TEST_ASSERT_EQUAL(20000, out[3].mV);
  TEST_ASSERT_EQUAL(3250, out[3].mA);

  int32_t mA = 0;
  TEST_ASSERT_EQUAL(20000, ch224q::contractVoltage_mV(out, 4, 20000, &mA));
  TEST_ASSERT_EQUAL(3250, mA);
  TEST_ASSERT_EQUAL(9000, ch224q::contractVoltage_mV(out, 4, 12000, &mA));
  // A 45 W charger without a 20 V level: the sink ends up at 15 V and the motor stays off.
  TEST_ASSERT_EQUAL(15000, ch224q::contractVoltage_mV(out, 3, 20000, &mA));
  TEST_ASSERT_EQUAL(3000, mA);
  TEST_ASSERT_EQUAL(0, ch224q::contractVoltage_mV(out, 0, 20000, &mA));

  uint8_t no_header[ch224q::kSrcCapLen] = {0};
  for (int i = 0; i < 4; ++i) put32(no_header + 4 * i, pdos[i]);
  TEST_ASSERT_EQUAL(4, ch224q::decodeSourceCaps(no_header, sizeof(no_header), out, 7));
  TEST_ASSERT_EQUAL(15000, out[2].mV);

  // A variable-supply object is reported but not as a fixed level.
  uint8_t mixed[ch224q::kSrcCapLen] = {0};
  mixed[0] = 0xA1; mixed[1] = 0x21;  // 2 objects
  put32(mixed + 2, pdos[0]);
  put32(mixed + 6, 0xC0000000u | fixedPdo(11000, 3000));  // PPS-style, not fixed
  TEST_ASSERT_EQUAL(2, ch224q::decodeSourceCaps(mixed, sizeof(mixed), out, 7));
  TEST_ASSERT_FALSE(out[1].fixed);
  TEST_ASSERT_EQUAL(5000, ch224q::contractVoltage_mV(out, 2, 20000, &mA));

  // Blocks that are not source capabilities are rejected, not guessed at.
  uint8_t zeros[ch224q::kSrcCapLen] = {0};
  TEST_ASSERT_EQUAL(0, ch224q::decodeSourceCaps(zeros, sizeof(zeros), out, 7));
  uint8_t ones[ch224q::kSrcCapLen];
  for (uint8_t& b : ones) b = 0xFF;
  TEST_ASSERT_EQUAL(0, ch224q::decodeSourceCaps(ones, sizeof(ones), out, 7));
  uint8_t not5v[ch224q::kSrcCapLen] = {0};
  put32(not5v, fixedPdo(9000, 3000));
  TEST_ASSERT_EQUAL(0, ch224q::decodeSourceCaps(not5v, sizeof(not5v), out, 7));
  TEST_ASSERT_EQUAL(0, ch224q::decodeSourceCaps(nullptr, 48, out, 7));
  TEST_ASSERT_EQUAL(0, ch224q::decodeSourceCaps(with_header, 3, out, 7));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_divider_matches_design_review);
  RUN_TEST(test_cc_classification_from_board_resistors);
  RUN_TEST(test_sink_attached_needs_exactly_one_rd);
  RUN_TEST(test_unit_input_matches_spec_table);
  RUN_TEST(test_source_budget);
  RUN_TEST(test_max_motor_current);
  RUN_TEST(test_allocate_out_off);
  RUN_TEST(test_allocate_out_on_protects_downstream);
  RUN_TEST(test_ch224q_status_and_current);
  RUN_TEST(test_ch224q_source_caps);
  return UNITY_END();
}
