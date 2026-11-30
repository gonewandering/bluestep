// MT6701 SSI frame decoding, CRC, bit alignment, turn counting and the lost-step check.
#include <unity.h>

#include <initializer_list>

#include <climits>

#include "lost_step.h"
#include "mt6701.h"

void setUp() {}
void tearDown() {}

// Independent CRC: plain polynomial long division of data * x^6 by x^6 + x + 1 (0x43).
static uint8_t crcByDivision(uint32_t data18) {
  uint32_t reg = data18 << 6;
  for (int bit = 23; bit >= 6; --bit)
    if (reg & (1u << bit)) reg ^= 0x43u << (bit - 6);
  return static_cast<uint8_t>(reg & 0x3F);
}

static void test_crc_hand_values() {
  TEST_ASSERT_EQUAL_HEX8(0x00, mt6701::crc6(0));
  TEST_ASSERT_EQUAL_HEX8(0x03, mt6701::crc6(1));      // x^6 mod p = x + 1
  TEST_ASSERT_EQUAL_HEX8(0x06, mt6701::crc6(2));
  TEST_ASSERT_EQUAL_HEX8(0x05, mt6701::crc6(3));
  TEST_ASSERT_EQUAL_HEX8(0x0C, mt6701::crc6(4));
  TEST_ASSERT_EQUAL_HEX8(0x23, mt6701::crc6(0x20));   // x^11 mod p = x^5 + x + 1
}

static void test_crc_matches_long_division_for_every_input() {
  for (uint32_t d = 0; d < (1u << 18); ++d) {
    if (mt6701::crc6(d) != crcByDivision(d)) {
      TEST_ASSERT_EQUAL_HEX8_MESSAGE(crcByDivision(d), mt6701::crc6(d), "crc mismatch");
    }
  }
}

static void test_frame_layout() {
  // Angle in the top 14 bits, then Mg[3:0], then the CRC.
  const uint32_t f = mt6701::encodeFrame(0x2ABC, 0x0);
  TEST_ASSERT_EQUAL_HEX32(0x2ABCu << 10, f & 0xFFFC00);
  const mt6701::Frame d = mt6701::decodeFrame(f);
  TEST_ASSERT_TRUE(d.crc_ok);
  TEST_ASSERT_EQUAL_HEX16(0x2ABC, d.angle);
  TEST_ASSERT_EQUAL(0, d.status);
  TEST_ASSERT_TRUE(d.field() == mt6701::Field::Normal);

  const mt6701::Frame weak = mt6701::decodeFrame(mt6701::encodeFrame(100, 0x2));
  TEST_ASSERT_TRUE(weak.crc_ok);
  TEST_ASSERT_TRUE(weak.field() == mt6701::Field::TooWeak);
  const mt6701::Frame strong = mt6701::decodeFrame(mt6701::encodeFrame(100, 0x1));
  TEST_ASSERT_TRUE(strong.field() == mt6701::Field::TooStrong);
  const mt6701::Frame lost = mt6701::decodeFrame(mt6701::encodeFrame(100, 0x8));
  TEST_ASSERT_TRUE(lost.lossOfTrack());
  TEST_ASSERT_FALSE(lost.pushButton());
  TEST_ASSERT_TRUE(mt6701::decodeFrame(mt6701::encodeFrame(100, 0x4)).pushButton());

  // Round trip over the whole angle range.
  for (uint32_t a = 0; a < 16384; ++a) {
    const mt6701::Frame r = mt6701::decodeFrame(mt6701::encodeFrame(static_cast<uint16_t>(a), a & 0xF));
    TEST_ASSERT_TRUE(r.crc_ok);
    TEST_ASSERT_EQUAL(a, r.angle);
    TEST_ASSERT_EQUAL(a & 0xF, r.status);
  }
}

static void test_crc_rejects_corruption() {
  for (uint16_t angle : {0, 1, 5000, 8191, 16383}) {
    const uint32_t good = mt6701::encodeFrame(angle, 0);
    for (int bit = 0; bit < 24; ++bit)   // every single-bit error
      TEST_ASSERT_FALSE(mt6701::decodeFrame(good ^ (1u << bit)).crc_ok);
    for (int bit = 0; bit < 23; ++bit)   // every adjacent double-bit error
      TEST_ASSERT_FALSE(mt6701::decodeFrame(good ^ (3u << bit)).crc_ok);
  }
  // A line stuck high (no encoder, pull-up on ENC_DO) is not a valid frame.
  TEST_ASSERT_FALSE(mt6701::decodeFrame(0xFFFFFF).crc_ok);
  // A line stuck low happens to be one, which is why the aligner wants a non-zero frame.
  TEST_ASSERT_TRUE(mt6701::decodeFrame(0x000000).crc_ok);
}

// A 32-clock capture with `offset` undefined leading bits (read as 1) and ones after the frame.
static uint32_t capture(uint16_t angle, uint8_t status, int offset) {
  const uint32_t frame = mt6701::encodeFrame(angle, status);
  const int shift = 8 - offset;
  const uint32_t lead = offset ? (~0u << (32 - offset)) : 0;
  const uint32_t tail = (1u << shift) - 1;
  return lead | (frame << shift) | tail;
}

static void test_aligner_locks_on_each_offset() {
  for (int offset = 0; offset < 3; ++offset) {
    mt6701::Aligner al;
    mt6701::Frame f;
    int first_good = -1;
    for (int i = 0; i < 40; ++i) {
      const uint16_t angle = static_cast<uint16_t>(1000 + 37 * i);  // shaft turning
      const bool ok = al.decode(capture(angle, 0, offset), f);
      if (ok) {
        if (first_good < 0) first_good = i;
        TEST_ASSERT_EQUAL(angle, f.angle);
      }
    }
    TEST_ASSERT_TRUE(al.locked());
    TEST_ASSERT_EQUAL(offset, al.offset());
    TEST_ASSERT_TRUE(first_good >= mt6701::Aligner::kLockCount - 1);
    TEST_ASSERT_TRUE(first_good < 30);
  }
}

static void test_aligner_ignores_dead_lines() {
  mt6701::Aligner al;
  mt6701::Frame f;
  for (int i = 0; i < 500; ++i) TEST_ASSERT_FALSE(al.decode(0x00000000, f));  // stuck low
  TEST_ASSERT_FALSE(al.locked());
  for (int i = 0; i < 500; ++i) TEST_ASSERT_FALSE(al.decode(0xFFFFFFFF, f));  // stuck high
  TEST_ASSERT_FALSE(al.locked());
  // The real encoder then appears: it locks normally.
  bool ok = false;
  for (int i = 0; i < 20; ++i) ok = al.decode(capture(static_cast<uint16_t>(200 + i), 0, 1), f);
  TEST_ASSERT_TRUE(ok);
  TEST_ASSERT_EQUAL(1, al.offset());

  // A shaft resting at exactly angle 0 is not a dead line: the frame is all zeros but
  // the bits around it are not, and it locks.
  mt6701::Aligner at_zero;
  ok = false;
  for (int i = 0; i < 20; ++i) ok = at_zero.decode(capture(0, 0, 1), f);
  TEST_ASSERT_TRUE(ok);
  TEST_ASSERT_EQUAL(0, f.angle);
}

static void test_aligner_keeps_lock_through_glitches_and_drops_it_when_lost() {
  mt6701::Aligner al;
  mt6701::Frame f;
  for (int i = 0; i < 20; ++i) al.decode(capture(static_cast<uint16_t>(300 + i), 0, 1), f);
  TEST_ASSERT_TRUE(al.locked());

  // One corrupted frame: rejected, lock kept, next frame good again.
  TEST_ASSERT_FALSE(al.decode(capture(400, 0, 1) ^ 0x00010000, f));
  TEST_ASSERT_TRUE(al.locked());
  TEST_ASSERT_TRUE(al.decode(capture(401, 0, 1), f));
  TEST_ASSERT_EQUAL(401, f.angle);

  // Angle 0 with status 0 is an all-zero frame and is valid once locked.
  TEST_ASSERT_TRUE(al.decode(capture(0, 0, 1), f));
  TEST_ASSERT_EQUAL(0, f.angle);

  // The encoder goes away: after a run of bad frames the lock is dropped.
  for (int i = 0; i < mt6701::Aligner::kUnlockCount; ++i)
    TEST_ASSERT_FALSE(al.decode(0xFFFFFFFF, f));
  TEST_ASSERT_FALSE(al.locked());
}

static void test_turn_tracker() {
  mt6701::TurnTracker t;
  TEST_ASSERT_FALSE(t.valid());
  TEST_ASSERT_EQUAL(1000, static_cast<int32_t>(t.update(1000)));
  TEST_ASSERT_TRUE(t.valid());
  TEST_ASSERT_EQUAL(8000, static_cast<int32_t>(t.update(8000)));   // no wrap inside a turn
  // Forward through zero.
  t.reset();
  t.update(16000);
  TEST_ASSERT_EQUAL(16384 + 100, static_cast<int32_t>(t.update(100)));
  // And back.
  TEST_ASSERT_EQUAL(16300, static_cast<int32_t>(t.update(16300)));
  // Backward through zero from a fresh start.
  t.reset();
  t.update(50);
  TEST_ASSERT_EQUAL(-84, static_cast<int32_t>(t.update(16300)));

  // Ten turns forward and twelve back in steps of just under half a turn.
  t.reset();
  int64_t expect = 0;
  uint16_t angle = 0;
  t.update(0);
  for (int i = 0; i < 10 * 16384 / 8000 + 1; ++i) {
    expect += 8000;
    angle = static_cast<uint16_t>((angle + 8000) % 16384);
    TEST_ASSERT_TRUE(t.update(angle) == expect);
  }
  for (int i = 0; i < 12 * 16384 / 8000 + 1; ++i) {
    expect -= 8000;
    angle = static_cast<uint16_t>((angle + 16384 - 8000) % 16384);
    TEST_ASSERT_TRUE(t.update(angle) == expect);
  }
  TEST_ASSERT_TRUE(expect < 0);
}

static void test_position_map() {
  loststep::PositionMap m;
  TEST_ASSERT_FALSE(m.synced());
  m.sync(0, 0);
  TEST_ASSERT_TRUE(m.synced());
  TEST_ASSERT_EQUAL(51200, m.toUsteps(16384));       // one turn
  TEST_ASSERT_EQUAL(25, m.toUsteps(8));              // 25 / 8 exactly
  TEST_ASSERT_EQUAL(-51200, m.toUsteps(-16384));
  TEST_ASSERT_EQUAL(512000, m.toUsteps(163840));

  m.setDirection(-1);
  m.sync(0, 0);
  TEST_ASSERT_EQUAL(-51200, m.toUsteps(16384));

  // After sync the encoder position reads as the commanded position, wherever both were.
  m.setDirection(1);
  m.sync(1000, 5000);
  TEST_ASSERT_EQUAL(5000, m.toUsteps(1000));
  TEST_ASSERT_EQUAL(5000 + 51200, m.toUsteps(1000 + 16384));
  m.setDirection(-1);
  m.sync(123456, -777);
  TEST_ASSERT_EQUAL(-777, m.toUsteps(123456));
  TEST_ASSERT_EQUAL(-777 - 25, m.toUsteps(123456 + 8));
}

static void test_lost_step_detector() {
  loststep::Detector d;
  // Normal load angle (under one full step) never trips.
  for (int i = 0; i < 1000; ++i) TEST_ASSERT_FALSE(d.update(10000, 10000 + 200, 0));
  TEST_ASSERT_EQUAL(200, d.deviation());

  // A slipped electrical cycle (4 full steps = 1024 microsteps) trips after 5 samples.
  for (int i = 0; i < 4; ++i) TEST_ASSERT_FALSE(d.update(10000, 10000 - 1024, 0));
  TEST_ASSERT_TRUE(d.update(10000, 10000 - 1024, 0));
  TEST_ASSERT_EQUAL(-1024, d.deviation());
  // Latched until reset, even if the positions agree again.
  TEST_ASSERT_TRUE(d.update(10000, 10000, 0));
  d.reset();
  TEST_ASSERT_FALSE(d.update(10000, 10000, 0));

  // A short excursion (fewer than 5 samples) is forgiven.
  for (int i = 0; i < 4; ++i) d.update(0, 2000, 0);
  d.update(0, 0, 0);
  for (int i = 0; i < 4; ++i) TEST_ASSERT_FALSE(d.update(0, 2000, 0));
}

static void test_lost_step_tolerance_grows_with_speed() {
  loststep::Detector d;
  TEST_ASSERT_EQUAL(512, d.tolerance(0));
  // 10 rev/s: 2 ms of sampling skew is 1024 microsteps.
  TEST_ASSERT_EQUAL(512 + 1024, d.tolerance(512000));
  TEST_ASSERT_EQUAL(512 + 1024, d.tolerance(-512000));
  for (int i = 0; i < 100; ++i) TEST_ASSERT_FALSE(d.update(0, 1000, 512000));
  for (int i = 0; i < 5; ++i) d.update(0, 1000, 0);  // the same error at standstill is a slip
  TEST_ASSERT_TRUE(d.tripped());
}

static void test_lost_step_wraps_like_xactual() {
  loststep::Detector d;
  // XACTUAL just below the 32-bit wrap, encoder position just past it.
  d.update(INT32_MAX - 10, INT32_MIN + 10, 0);
  TEST_ASSERT_EQUAL(21, d.deviation());
  TEST_ASSERT_FALSE(d.tripped());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_crc_hand_values);
  RUN_TEST(test_crc_matches_long_division_for_every_input);
  RUN_TEST(test_frame_layout);
  RUN_TEST(test_crc_rejects_corruption);
  RUN_TEST(test_aligner_locks_on_each_offset);
  RUN_TEST(test_aligner_ignores_dead_lines);
  RUN_TEST(test_aligner_keeps_lock_through_glitches_and_drops_it_when_lost);
  RUN_TEST(test_turn_tracker);
  RUN_TEST(test_position_map);
  RUN_TEST(test_lost_step_detector);
  RUN_TEST(test_lost_step_tolerance_grows_with_speed);
  RUN_TEST(test_lost_step_wraps_like_xactual);
  return UNITY_END();
}
