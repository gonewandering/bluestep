// Motor rail sequencing, chain OUT port gating and the LED mapping.
#include <unity.h>

#include <initializer_list>

#include "out_port.h"
#include "rail_fsm.h"
#include "status_led.h"

using btstep::FaultCode;

void setUp() {}
void tearDown() {}

// --------------------------------------------------------------------- rail
namespace {

struct RailBench {
  rail::Fsm fsm;
  rail::Inputs in;
  rail::Outputs out;
  int init_requests = 0;

  rail::Outputs step(uint32_t dt_ms = 1) {
    in.now_ms += dt_ms;
    out = fsm.step(in);
    // Invariants from the design review, checked on every single step:
    // SLEEPN is never high while VMOT is off, and the driver is never used asleep.
    if (out.sleepn) TEST_ASSERT_TRUE_MESSAGE(out.vmot_en, "SLEEPN high with VMOT_EN low");
    if (out.driver_ready) TEST_ASSERT_TRUE_MESSAGE(out.sleepn, "driver ready while asleep");
    if (out.start_init) {
      TEST_ASSERT_TRUE_MESSAGE(out.sleepn, "init requested while asleep");
      ++init_requests;
    }
    return out;
  }

  // Runs the normal power-up to Ready; VMOT follows VMOT_EN.
  void bringUp() {
    in.vbus_mV = 20000;
    in.want_on = true;
    for (int i = 0; i < 200 && fsm.state() != rail::State::Ready; ++i) {
      step();
      in.vmot_mV = out.vmot_en ? 19900 : 0;
      if (out.start_init) fsm.driverInitResult(true);
    }
    TEST_ASSERT_TRUE(fsm.state() == rail::State::Ready);
  }
};

}  // namespace

static void test_rail_boots_off() {
  RailBench b;
  b.step();
  TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Off);
  TEST_ASSERT_FALSE(b.out.vmot_en);
  TEST_ASSERT_FALSE(b.out.sleepn);
  TEST_ASSERT_FALSE(b.out.driver_ready);
}

static void test_rail_stays_off_without_20v() {
  RailBench b;
  b.in.want_on = true;
  for (int32_t v : {0, 5000, 9000, 15000, 17900}) {  // 5 V charger, or a lower PD level
    b.in.vbus_mV = v;
    for (int i = 0; i < 50; ++i) b.step();
    TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Off);
    TEST_ASSERT_FALSE(b.out.vmot_en);
  }
  b.in.vbus_mV = 23000;  // too high as well
  for (int i = 0; i < 50; ++i) b.step();
  TEST_ASSERT_FALSE(b.out.vmot_en);
  TEST_ASSERT_TRUE(b.fsm.fault() == FaultCode::None);
}

static void test_rail_power_up_sequence_and_timing() {
  RailBench b;
  b.in.vbus_mV = 20000;
  b.in.want_on = true;

  b.step();  // t = 1
  TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Rising);
  TEST_ASSERT_TRUE(b.out.vmot_en);
  TEST_ASSERT_FALSE(b.out.sleepn);
  const uint32_t t_en = b.in.now_ms;

  // VMOT is up within 4 ms, but SLEEPN must wait for the settle time.
  b.in.vmot_mV = 19900;
  uint32_t t_sleepn = 0, t_init = 0;
  for (int i = 0; i < 100 && !t_init; ++i) {
    b.step();
    if (b.out.sleepn && !t_sleepn) t_sleepn = b.in.now_ms;
    if (b.out.start_init) t_init = b.in.now_ms;
  }
  TEST_ASSERT_GREATER_OR_EQUAL(10, t_sleepn - t_en);
  // First SPI access at least 2.5 ms after SLEEPN (the firmware waits 5 ms).
  TEST_ASSERT_GREATER_OR_EQUAL(3, t_init - t_sleepn);
  TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Init);
  TEST_ASSERT_FALSE(b.out.driver_ready);

  b.step();
  TEST_ASSERT_FALSE(b.out.start_init);  // requested exactly once
  b.fsm.driverInitResult(true);
  b.step();
  TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Ready);
  TEST_ASSERT_TRUE(b.out.driver_ready);
  TEST_ASSERT_EQUAL(1, b.init_requests);
}

static void test_rail_reinitialises_driver_after_every_cycle() {
  RailBench b;
  b.bringUp();
  TEST_ASSERT_EQUAL(1, b.init_requests);
  for (int cycle = 2; cycle <= 4; ++cycle) {
    b.in.want_on = false;
    b.step();
    TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Off);
    TEST_ASSERT_FALSE(b.out.vmot_en);
    TEST_ASSERT_FALSE(b.out.sleepn);
    b.in.vmot_mV = 0;
    b.bringUp();
    TEST_ASSERT_EQUAL(cycle, b.init_requests);
  }
}

static void test_rail_timeout_when_vmot_does_not_rise() {
  RailBench b;
  b.in.vbus_mV = 20000;
  b.in.want_on = true;
  b.in.vmot_mV = 3000;
  for (int i = 0; i < 99; ++i) b.step();
  TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Rising);
  for (int i = 0; i < 5; ++i) b.step();
  TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Fault);
  TEST_ASSERT_TRUE(b.fsm.fault() == FaultCode::RailTimeout);
  TEST_ASSERT_FALSE(b.out.vmot_en);
  TEST_ASSERT_FALSE(b.out.sleepn);
}

static void test_rail_efuse_fault_blanked_then_latched() {
  RailBench b;
  b.in.vbus_mV = 20000;
  b.in.want_on = true;
  b.in.efuse_fault = true;  // FLTn low from the start, VMOT not coming up: a short
  b.step();
  for (int i = 0; i < 20; ++i) b.step();
  TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Rising);  // blanking + debounce not over
  for (int i = 0; i < 10; ++i) b.step();
  TEST_ASSERT_TRUE(b.fsm.fault() == FaultCode::VmotEfuse);
  TEST_ASSERT_FALSE(b.out.vmot_en);

  // The fault stays latched even though want_on is still set and FLTn released.
  b.in.efuse_fault = false;
  for (int i = 0; i < 300; ++i) b.step();
  TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Fault);
  TEST_ASSERT_FALSE(b.out.vmot_en);

  // A fault in Ready trips too: the eFuse limits or shuts down, so VMOT sags.
  RailBench c;
  c.bringUp();
  c.in.efuse_fault = true;
  c.in.vmot_mV = 17000;
  for (int i = 0; i < 19; ++i) c.step();
  TEST_ASSERT_TRUE(c.fsm.state() == rail::State::Ready);  // not yet: debounce
  for (int i = 0; i < 3; ++i) c.step();
  TEST_ASSERT_TRUE(c.fsm.fault() == FaultCode::VmotEfuse);
}

static void test_rail_fltn_during_braking_is_not_a_fault() {
  // TPS25947 table 7-3: FLT is low while the eFuse blocks reverse current, which is
  // what it does whenever the braking motor lifts VMOT above VBUS.
  RailBench b;
  b.bringUp();
  b.in.efuse_fault = true;
  for (int32_t vmot : {20100, 21000, 22500, 20050, 19950}) {  // up, and back to just under VBUS
    b.in.vmot_mV = vmot;
    for (int i = 0; i < 500; ++i) b.step();
    TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Ready);
  }
  // ADC mismatch between the two channels (a few hundred mV) must not matter either.
  b.in.vmot_mV = 19500;
  for (int i = 0; i < 500; ++i) b.step();
  TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Ready);

  // A short low pulse with VMOT sagging is forgiven; a lasting one is not.
  b.in.vmot_mV = 17000;
  for (int i = 0; i < 10; ++i) b.step();
  b.in.efuse_fault = false;
  b.step();
  b.in.efuse_fault = true;
  for (int i = 0; i < 15; ++i) b.step();
  TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Ready);
  for (int i = 0; i < 10; ++i) b.step();
  TEST_ASSERT_TRUE(b.fsm.fault() == FaultCode::VmotEfuse);
}

static void test_rail_supply_faults_in_ready() {
  {
    RailBench b; b.bringUp();
    b.in.vmot_mV = 14000;  // rail collapsed, supply still there
    b.step();
    TEST_ASSERT_TRUE(b.fsm.fault() == FaultCode::RailLost);
  }
  {
    RailBench b; b.bringUp();
    b.in.vmot_mV = 2000;   // the same with FLTn low: the eFuse shut down, named at once
    b.in.efuse_fault = true;
    b.step();
    TEST_ASSERT_TRUE(b.fsm.fault() == FaultCode::VmotEfuse);
  }
  {
    RailBench b; b.bringUp();
    b.in.vbus_mV = 5000;   // charger fell back to 5 V
    b.in.vmot_mV = 5000;
    b.step();
    TEST_ASSERT_TRUE(b.fsm.fault() == FaultCode::VbusLost);
    TEST_ASSERT_FALSE(b.out.vmot_en);
  }
  {
    RailBench b; b.bringUp();
    b.in.vbus_mV = 22600;
    b.step();
    TEST_ASSERT_TRUE(b.fsm.fault() == FaultCode::VbusOver);
  }
  {
    RailBench b; b.bringUp();  // normal droop under load is not a fault
    b.in.vbus_mV = 18500;
    b.in.vmot_mV = 18300;
    for (int i = 0; i < 100; ++i) b.step();
    TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Ready);
  }
}

static void test_rail_driver_init_failure_and_timeout() {
  RailBench b;
  b.in.vbus_mV = 20000;
  b.in.want_on = true;
  for (int i = 0; i < 100 && !b.out.start_init; ++i) { b.step(); b.in.vmot_mV = 19900; }
  b.fsm.driverInitResult(false);
  b.step();
  TEST_ASSERT_TRUE(b.fsm.fault() == FaultCode::DriverComm);
  TEST_ASSERT_FALSE(b.out.sleepn);

  RailBench c;
  c.in.vbus_mV = 20000;
  c.in.want_on = true;
  for (int i = 0; i < 100 && !c.out.start_init; ++i) { c.step(); c.in.vmot_mV = 19900; }
  for (int i = 0; i < 600; ++i) c.step();  // nobody reports a result
  TEST_ASSERT_TRUE(c.fsm.fault() == FaultCode::DriverComm);
}

static void test_rail_external_trip_and_clear() {
  RailBench b;
  b.bringUp();
  b.fsm.trip(FaultCode::Overvoltage);
  b.step();
  TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Fault);
  TEST_ASSERT_FALSE(b.out.vmot_en);
  TEST_ASSERT_FALSE(b.out.sleepn);
  TEST_ASSERT_FALSE(b.out.driver_ready);

  b.fsm.trip(FaultCode::DriverError);  // the first cause is kept
  TEST_ASSERT_TRUE(b.fsm.fault() == FaultCode::Overvoltage);

  // Clearing goes to Off. The rail comes back only through the full sequence.
  b.in.want_on = false;
  b.fsm.clearFault();
  b.step();
  TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Off);
  TEST_ASSERT_TRUE(b.fsm.fault() == FaultCode::None);
  TEST_ASSERT_FALSE(b.out.vmot_en);
  b.in.vmot_mV = 0;
  b.bringUp();
  TEST_ASSERT_EQUAL(2, b.init_requests);

  b.fsm.trip(FaultCode::None);  // not a fault
  TEST_ASSERT_TRUE(b.fsm.state() == rail::State::Ready);
}

// ----------------------------------------------------------------- OUT port
namespace {

struct OutBench {
  outport::Fsm fsm;
  outport::Inputs in;
  bool en = false;

  OutBench() {
    in.supply_ok = true;
    in.budget_ok = true;
  }
  bool run(uint32_t ms) {
    for (uint32_t i = 0; i < ms; ++i) { ++in.now_ms; en = fsm.step(in); }
    return en;
  }
  void attach() { in.cc1 = sense::CcState::Rd; in.cc2 = sense::CcState::Open; }
  void detach() { in.cc1 = sense::CcState::Open; in.cc2 = sense::CcState::Open; }
};

}  // namespace

static void test_out_off_until_armed() {
  OutBench b;
  b.attach();  // a sink is plugged in at boot
  TEST_ASSERT_FALSE(b.run(1000));
  TEST_ASSERT_TRUE(b.fsm.state() == outport::State::Disarmed);
}

static void test_out_needs_rd_for_debounce_time() {
  OutBench b;
  b.in.armed = true;
  TEST_ASSERT_FALSE(b.run(500));  // armed, nothing attached
  TEST_ASSERT_TRUE(b.fsm.reason() == outport::Reason::NoSink);

  b.attach();
  TEST_ASSERT_FALSE(b.run(140));
  TEST_ASSERT_TRUE(b.fsm.reason() == outport::Reason::Debounce);
  TEST_ASSERT_TRUE(b.run(20));
  TEST_ASSERT_TRUE(b.fsm.on());

  // A contact bounce during the debounce restarts it.
  OutBench c;
  c.in.armed = true;
  c.attach();
  c.run(100);
  c.detach();
  c.run(2);
  c.attach();
  TEST_ASSERT_FALSE(c.run(100));
  TEST_ASSERT_TRUE(c.run(60));
}

static void test_out_rejects_accessories() {
  using sense::CcState;
  OutBench b;
  b.in.armed = true;
  b.in.cc1 = CcState::Rd; b.in.cc2 = CcState::Rd;   // debug accessory
  TEST_ASSERT_FALSE(b.run(1000));
  b.in.cc1 = CcState::Ra; b.in.cc2 = CcState::Ra;   // audio accessory
  TEST_ASSERT_FALSE(b.run(1000));
  b.in.cc1 = CcState::Ra; b.in.cc2 = CcState::Open; // cable with nothing on the far end
  TEST_ASSERT_FALSE(b.run(1000));
  b.in.cc1 = CcState::Ra; b.in.cc2 = CcState::Rd;   // sink through a powered cable
  TEST_ASSERT_TRUE(b.run(200));
}

static void test_out_off_on_removal() {
  OutBench b;
  b.in.armed = true;
  b.attach();
  TEST_ASSERT_TRUE(b.run(200));
  b.detach();
  TEST_ASSERT_TRUE(b.run(20));   // shorter than the detach debounce
  b.attach();
  TEST_ASSERT_TRUE(b.run(50));
  b.detach();
  TEST_ASSERT_FALSE(b.run(40));
  TEST_ASSERT_TRUE(b.fsm.state() == outport::State::Detecting);
  // Plugging in again needs the full attach debounce.
  b.attach();
  TEST_ASSERT_FALSE(b.run(100));
  TEST_ASSERT_TRUE(b.run(60));
}

static void test_out_fault_latches_until_rearmed() {
  OutBench b;
  b.in.armed = true;
  b.attach();
  TEST_ASSERT_TRUE(b.run(200));
  // A few ms of FLTn (reverse-current blocking during a supply dip) is not a fault.
  b.in.efuse_fault = true;
  TEST_ASSERT_TRUE(b.run(15));
  b.in.efuse_fault = false;
  TEST_ASSERT_TRUE(b.run(5));
  // A lasting one is.
  b.in.efuse_fault = true;
  TEST_ASSERT_TRUE(b.run(19));
  TEST_ASSERT_FALSE(b.run(2));
  TEST_ASSERT_TRUE(b.fsm.state() == outport::State::Fault);
  b.in.efuse_fault = false;
  TEST_ASSERT_FALSE(b.run(2000));  // no automatic retry into a short
  b.in.armed = false;
  b.run(1);
  TEST_ASSERT_TRUE(b.fsm.state() == outport::State::Disarmed);
  b.in.armed = true;
  TEST_ASSERT_TRUE(b.run(200));

  // FLTn already low when OUT is switched on (a shorted port): off after blanking + debounce.
  OutBench c;
  c.in.armed = true;
  c.attach();
  c.in.efuse_fault = true;
  c.run(151);
  TEST_ASSERT_TRUE(c.fsm.on());
  c.run(20);
  TEST_ASSERT_TRUE(c.fsm.on());
  c.run(10);
  TEST_ASSERT_TRUE(c.fsm.state() == outport::State::Fault);
}

static void test_out_follows_supply_and_budget() {
  OutBench b;
  b.in.armed = true;
  b.attach();
  b.in.supply_ok = false;
  TEST_ASSERT_FALSE(b.run(500));
  TEST_ASSERT_TRUE(b.fsm.reason() == outport::Reason::NoSupply);
  b.in.supply_ok = true;
  b.in.budget_ok = false;
  TEST_ASSERT_FALSE(b.run(500));
  TEST_ASSERT_TRUE(b.fsm.reason() == outport::Reason::Budget);
  b.in.budget_ok = true;
  TEST_ASSERT_TRUE(b.run(200));

  b.in.supply_ok = false;      // supply drops while on: off at once
  TEST_ASSERT_FALSE(b.run(1));
  b.in.supply_ok = true;
  TEST_ASSERT_TRUE(b.run(200));
  b.in.budget_ok = false;
  TEST_ASSERT_FALSE(b.run(1));
  b.in.armed = false;
  b.in.budget_ok = true;
  TEST_ASSERT_FALSE(b.run(500));
}

// ---------------------------------------------------------------------- LED
static void test_led_patterns() {
  using led::Color;
  led::View v;
  TEST_ASSERT_TRUE(led::patternFor(v).color == Color::Blue);       // 5 V only
  TEST_ASSERT_NOT_EQUAL(0, led::patternFor(v).off_ms);
  v.supply_20v = true;
  TEST_ASSERT_TRUE(led::patternFor(v).color == Color::Blue);
  TEST_ASSERT_EQUAL(0, led::patternFor(v).off_ms);                  // steady
  v.enabled = true;
  TEST_ASSERT_TRUE(led::patternFor(v).color == Color::Green);
  v.warning = true;
  TEST_ASSERT_TRUE(led::patternFor(v).color == Color::Yellow);
  v.fault = true;                                                   // fault wins over everything
  TEST_ASSERT_TRUE(led::patternFor(v).color == Color::Red);

  const led::Pattern blink = {Color::Red, 150, 150};
  TEST_ASSERT_TRUE(led::colorAt(blink, 0) == Color::Red);
  TEST_ASSERT_TRUE(led::colorAt(blink, 149) == Color::Red);
  TEST_ASSERT_TRUE(led::colorAt(blink, 150) == Color::Off);
  TEST_ASSERT_TRUE(led::colorAt(blink, 300) == Color::Red);
  const led::Pattern steady = {Color::Green, 0, 0};
  TEST_ASSERT_TRUE(led::colorAt(steady, 12345) == Color::Green);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_rail_boots_off);
  RUN_TEST(test_rail_stays_off_without_20v);
  RUN_TEST(test_rail_power_up_sequence_and_timing);
  RUN_TEST(test_rail_reinitialises_driver_after_every_cycle);
  RUN_TEST(test_rail_timeout_when_vmot_does_not_rise);
  RUN_TEST(test_rail_efuse_fault_blanked_then_latched);
  RUN_TEST(test_rail_fltn_during_braking_is_not_a_fault);
  RUN_TEST(test_rail_supply_faults_in_ready);
  RUN_TEST(test_rail_driver_init_failure_and_timeout);
  RUN_TEST(test_rail_external_trip_and_clear);
  RUN_TEST(test_out_off_until_armed);
  RUN_TEST(test_out_needs_rd_for_debounce_time);
  RUN_TEST(test_out_rejects_accessories);
  RUN_TEST(test_out_off_on_removal);
  RUN_TEST(test_out_fault_latches_until_rearmed);
  RUN_TEST(test_out_follows_supply_and_budget);
  RUN_TEST(test_led_patterns);
  return UNITY_END();
}
