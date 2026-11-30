// Runs the real control code (src/controller.cpp and src/motion.cpp, unmodified) against
// a simulated board: eFuses, TMC5240, MT6701, CH224Q. Checks the order in which the pins
// move and what happens on faults. The simulation is only as good as its model of the
// chips; it does not replace the bring-up checklist.
#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "board.h"
#include "mt6701.h"
#include "sense.h"
#include "tmc5240.h"

#include "../../src/config_store.h"
#include "../../src/controller.h"
#include "../../src/drivers.h"
#include "../../src/hal.h"
#include "../../src/wifi.h"

// ===================================================================== board
namespace sim {

using namespace tmc5240;

constexpr double kV = kFclk_Hz / 16777216.0;                    // velocity register to usteps/s
constexpr double kA = kFclk_Hz * kFclk_Hz / 2199023255552.0;    // acceleration register to usteps/s^2
constexpr uint32_t kWake_ms = 3;                                // the real chip needs 2.5 ms

struct Board {
  uint32_t now = 1000;

  // Supply and PD
  int32_t vbus_mV = 5000;
  bool pd_present = true, pd_contract = false;
  int32_t pd_mA = 0;

  // Outputs driven by the firmware
  bool vmot_en = false, out_en = false, sleepn = false, bridge = false;
  led::Color led = led::Color::Off;

  // Knobs for the tests
  bool vmot_stuck_low = false;   // the VMOT eFuse never turns on
  int32_t vmot_lift_mV = 0;      // braking energy on the capacitor
  int32_t vmot_sag_mV = 0;       // eFuse limiting
  bool vmot_flt = false, out_flt = false;
  int32_t cc1_mV = 3300, cc2_mV = 3300;
  bool button = false;
  bool tmc_fitted = true;
  uint32_t gstat_sticky = 0;     // GSTAT bits that cannot be cleared
  int ov_idle = 0;               // TMC_OV level without overvoltage
  bool ov_dead = false;          // the OV output never moves
  bool diag0_low = false;
  bool enc_fitted = true;
  int enc_dir = 1;
  bool rotor_stalled = false;
  double pull_in = 100;          // rotor jump when the bridge switches on, usteps

  // TMC5240 state
  uint32_t reg[128] = {};
  bool awake = false, wake_pending = false;
  uint32_t t_wake = 0;
  uint8_t pending_addr = 0;
  double x = 0, v = 0;           // ramp generator: usteps, usteps/s
  double rotor = 0, rotor_offset = 0;

  // What the firmware did
  std::vector<std::string> events;
  std::vector<std::string> violations;
  uint32_t t_vmot_en = 0, t_sleepn = 0, t_first_spi = 0, t_bridge = 0;
  int spi_count = 0, wakes = 0, saves = 0, wifi_forgets = 0;
  bool restarted = false;

  int32_t vmot() const {
    if (!vmot_en || vmot_stuck_low) return 0;
    return vbus_mV + vmot_lift_mV - vmot_sag_mV;
  }
  void violation(const std::string& what) { violations.push_back(what); }
};

Board g;

void tmcReset() {
  std::memset(g.reg, 0, sizeof(g.reg));
  g.reg[reg::GCONF] = 0x08;
  g.reg[reg::GSTAT] = kGstatReset | kGstatVmUvlo;
  g.reg[reg::DRV_CONF] = 0x20;
  g.reg[reg::IHOLD_IRUN] = 0x00070A03;
  g.reg[reg::TPOWERDOWN] = 10;
  g.reg[reg::D1] = g.reg[reg::D2] = g.reg[reg::VSTOP] = 10;
  g.reg[reg::OTW_OV_VTH] = 0x0B920F25;
  g.reg[reg::CHOPCONF] = 0x00410153;
  g.x = 0;
  g.v = 0;
  g.pending_addr = 0;
}

int32_t xTarget() { return static_cast<int32_t>(g.reg[reg::XTARGET]); }
int32_t xActual() { return static_cast<int32_t>(std::llround(g.x)); }

void rampStep(double dt) {
  const uint32_t mode = g.reg[reg::RAMPMODE] & 3;
  const double vmax = g.reg[reg::VMAX] * kV;
  const double amax = g.reg[reg::AMAX] * kA;
  const double dmax = g.reg[reg::DMAX] * kA;
  double v_des = g.v, rate = amax;
  if (mode == kModeVelPos) v_des = vmax;
  else if (mode == kModeVelNeg) v_des = -vmax;
  else if (mode == kModePosition) {
    const double err = xTarget() - g.x;
    if (std::fabs(err) < 1.0 && std::fabs(g.v) <= 2 * dmax * dt + 1) {
      g.x = xTarget();
      g.v = 0;
      return;
    }
    v_des = std::copysign(std::min(vmax, std::sqrt(2 * dmax * std::fabs(err))), err);
    if (std::fabs(v_des) < std::fabs(g.v) || v_des * g.v < 0) rate = dmax;
  }
  if (mode != kModeHold) g.v += std::clamp(v_des - g.v, -rate * dt, rate * dt);
  g.x += g.v * dt;
}

// One millisecond of the board.
void step() {
  ++g.now;
  const bool powered = g.tmc_fitted && g.vmot() >= 5000;
  if (powered && g.sleepn) {
    if (!g.wake_pending && !g.awake) {
      g.wake_pending = true;
      g.t_wake = g.now;
    }
    if (g.wake_pending && g.now - g.t_wake >= kWake_ms) {
      g.wake_pending = false;
      g.awake = true;
      ++g.wakes;
      tmcReset();  // registers are lost whenever the chip was off or asleep
    }
  } else {
    g.wake_pending = false;
    g.awake = false;
  }
  if (g.awake) rampStep(1e-3);

  // The rotor follows the ramp generator only while the bridge drives it.
  if (g.awake && g.bridge && !g.rotor_stalled) g.rotor = g.x + g.rotor_offset;
}

uint32_t rampStat() {
  uint32_t s = g.reg[reg::RAMP_STAT] & kRampEventsW1C;
  if (g.v == 0) s |= kRampVzero;
  if ((g.reg[reg::RAMPMODE] & 3) == kModePosition && xActual() == xTarget()) s |= kRampPositionReached;
  return s;
}

uint32_t readReg(uint8_t addr) {
  switch (addr) {
    case reg::IOIN:            return (0x40u << 24) | kIoinExtResDet | (g.bridge ? 0 : kIoinDrvEnn);
    case reg::XACTUAL:         return static_cast<uint32_t>(xActual());
    case reg::VACTUAL:         return static_cast<uint32_t>(std::llround(g.v / kV)) & 0xFFFFFF;
    case reg::RAMP_STAT:       return rampStat();
    case reg::ADC_VSUPPLY_AIN: return supply_mV_toAdc(g.vmot());
    case reg::ADC_TEMP:        return temp_C_toAdc(40);
    case reg::DRV_STATUS:      return g.reg[reg::DRV_STATUS] | (g.v == 0 ? kDrvStst : 0);
    default:                   return g.reg[addr & 0x7F];
  }
}

Reply spi(const Datagram& d) {
  ++g.spi_count;
  if (!g.sleepn) g.violation("SPI access while SLEEPN is low");
  if (g.sleepn && g.t_first_spi == 0) g.t_first_spi = g.now;
  if (!g.awake) {
    if (g.wake_pending) g.violation("SPI access before the 2.5 ms wake time");
    return {0xFF, 0xFFFFFFFF};
  }
  Reply r;
  r.data = readReg(g.pending_addr);
  const uint8_t addr = d.b[0] & 0x7F;
  if (d.b[0] & 0x80) {
    const uint32_t value = decodeReply(d.b).data;
    if (addr == reg::GSTAT) g.reg[addr] &= ~value | g.gstat_sticky;
    else if (addr == reg::RAMP_STAT) g.reg[addr] &= ~value;
    else if (addr == reg::XACTUAL) {
      // Bookkeeping only: the rotor stays where it is.
      const double x_new = static_cast<int32_t>(value);
      g.rotor_offset += g.x - x_new;
      g.x = x_new;
    }
    else g.reg[addr] = value;
  }
  g.pending_addr = addr;
  const uint32_t rs = rampStat();
  r.status = static_cast<uint8_t>((g.reg[reg::GSTAT] & 3) | (g.v == 0 ? kSpiStandstill : 0) |
                                  ((rs & kRampPositionReached) ? kSpiPositionReached : 0));
  return r;
}

int ovPin() {
  if (!g.awake) return 1;  // open drain with pull-up
  if (g.ov_dead) return g.ov_idle;
  const bool over = g.vmot() >= supplyAdcTo_mV(g.reg[reg::OTW_OV_VTH] & 0x1FFF);
  return over ? !g.ov_idle : g.ov_idle;
}

uint32_t encoderRaw() {
  if (!g.enc_fitted) return 0xFFFFFFFF;
  const long counts = std::lround(g.rotor * board::kEncoderCountsPerRev / board::kUstepsPerRev) * g.enc_dir;
  const uint16_t angle = static_cast<uint16_t>(((counts % 16384) + 16384) % 16384);
  // One undefined bit before the frame, ones after it.
  return 0x80000000u | (mt6701::encodeFrame(angle, 0) << 7) | 0x7Fu;
}

}  // namespace sim

// =============================================== board interface, simulated
void esp_restart() { sim::g.restarted = true; }
void vTaskDelay(TickType_t ticks) {
  for (TickType_t i = 0; i < ticks; ++i) sim::step();
}

namespace hal {
using sim::g;

uint32_t millis() { return g.now; }
bool initAdc() { return true; }
void initSafe() {}
void wakeOnFaultLines(TaskHandle_t) {}

int32_t adcPin_mV(int channel, int) {
  switch (channel) {
    case board::kAdcChVbus:   return sense::dividerPin_mV(g.vbus_mV);
    case board::kAdcChVmot:   return sense::dividerPin_mV(g.vmot());
    case board::kAdcChOutCc1: return g.cc1_mV;
    case board::kAdcChOutCc2: return g.cc2_mV;
  }
  return 0;
}

void setVmotEn(bool on) {
  if (on == g.vmot_en) return;
  if (on && (g.vbus_mV < 18000 || g.vbus_mV > 22500)) g.violation("VMOT_EN raised without a 20 V supply");
  if (!on && g.sleepn) g.violation("VMOT_EN dropped while SLEEPN is still high");
  g.vmot_en = on;
  if (on) g.t_vmot_en = g.now;
  g.events.push_back(on ? "vmot_en=1" : "vmot_en=0");
}

void setSleepN(bool awake) {
  if (awake == g.sleepn) return;
  if (awake && g.vmot() < 16000) g.violation("SLEEPN raised while VMOT is off");
  if (!awake && g.bridge) g.violation("SLEEPN dropped while the bridge is still on");
  g.sleepn = awake;
  if (awake) { g.t_sleepn = g.now; g.t_first_spi = 0; }
  g.events.push_back(awake ? "sleepn=1" : "sleepn=0");
}

void setBridge(bool on) {
  if (on == g.bridge) return;
  if (on) {
    using namespace tmc5240;
    if (!g.awake) g.violation("bridge enabled with the driver asleep");
    if (g.reg[reg::GSTAT] & kGstatReset & ~g.gstat_sticky) g.violation("bridge enabled before the driver was configured");
    if ((g.reg[reg::CHOPCONF] & 0xF) == 0) g.violation("bridge enabled with TOFF = 0");
    const uint32_t gs = g.reg[reg::GLOBAL_SCALER];
    if (gs >= 1 && gs <= 31) g.violation("illegal GLOBAL_SCALER");
    if (g.reg[reg::IHOLD_IRUN] == 0x00070A03) g.violation("bridge enabled with the reset-default current");
    // The rotor pulls into the nearest full step.
    g.rotor += g.pull_in;
    g.rotor_offset = g.rotor - g.x;
    g.t_bridge = g.now;
  }
  g.bridge = on;
  g.events.push_back(on ? "bridge=1" : "bridge=0");
}

void setOutEn(bool on) {
  if (on == g.out_en) return;
  if (on) {
    const bool rd1 = g.cc1_mV >= 800 && g.cc1_mV < 2600, rd2 = g.cc2_mV >= 800 && g.cc2_mV < 2600;
    if (rd1 == rd2) g.violation("OUT_EN raised without a sink on exactly one CC line");
    if (g.vbus_mV < 18000) g.violation("OUT_EN raised without a 20 V supply");
  }
  g.out_en = on;
  g.events.push_back(on ? "out_en=1" : "out_en=0");
}

void setLed(led::Color c) { g.led = c; }
bool vmotFault() { return g.vmot_flt; }
bool outFault() { return g.out_flt; }
bool pdGood() { return g.pd_contract; }
bool diag0Low() { return g.diag0_low; }
bool diag1Low() { return false; }
int ovLevel() { return sim::ovPin(); }
bool auxHigh() { return true; }
bool buttonPressed() { return g.button; }
}  // namespace hal

namespace tmc {
uint8_t write(uint8_t addr, uint32_t value) {
  return sim::spi(tmc5240::encodeWrite(addr, value)).status;
}
uint8_t readMany(const uint8_t* addrs, size_t n, uint32_t* values) {
  uint8_t status = 0xFF;
  if (n == 0) return status;
  sim::spi(tmc5240::encodeRead(addrs[0]));
  for (size_t i = 0; i < n; ++i) {
    const tmc5240::Reply r = sim::spi(tmc5240::encodeRead(i + 1 < n ? addrs[i + 1] : addrs[i]));
    values[i] = r.data;
    status = r.status;
  }
  return status;
}
uint32_t read(uint8_t addr, uint8_t* status) {
  uint32_t v = 0;
  const uint8_t s = readMany(&addr, 1, &v);
  if (status) *status = s;
  return v;
}
}  // namespace tmc

namespace enc {
uint32_t readRaw() { return sim::encoderRaw(); }
}  // namespace enc

namespace pd {
bool poll(Info& info) {
  info = Info();
  info.present = sim::g.pd_present;
  if (!info.present) return false;
  info.addr = 0x22;
  info.contract = sim::g.pd_contract;
  info.status.pd = info.contract;
  info.source_mA = info.contract ? sim::g.pd_mA : 0;
  return true;
}
}  // namespace pd

namespace wifi {
bool setCredentials(const char*, const char*) { return true; }
void forget() { ++sim::g.wifi_forgets; }
bool configured() { return false; }
void ip(char* out, size_t size) { if (size) out[0] = '\0'; }
}  // namespace wifi

namespace config {
bool save(const settings::Settings&, const char*) { ++sim::g.saves; return true; }
}  // namespace config

// ======================================================= the code under test
#include "../../src/motion.cpp"
#include "../../src/controller.cpp"

// ==================================================================== tests
namespace {

using sim::g;
using namespace tmc5240;

struct Rig {
  controller::Controller ctl{settings::Settings()};

  void run(uint32_t ms) {
    for (uint32_t i = 0; i < ms; ++i) {
      sim::step();
      ctl.fast(g.now);
      if (g.now % 10 == 0) ctl.slow(g.now);
    }
  }
  std::string cmd(const char* line) {
    char reply[controller::kReplySize];
    ctl.handle(line, reply, sizeof(reply), g.now);
    return reply;
  }
  bool statusHas(const char* text) { return cmd("status").find(text) != std::string::npos; }
  // A 60 W charger has negotiated 20 V.
  void charger(int32_t mA = 3000) {
    g.vbus_mV = 20000;
    g.pd_contract = true;
    g.pd_mA = mA;
    run(600);  // one PD poll
  }
  // Enables the motor and waits until it accepts moves.
  void enable() {
    TEST_ASSERT_EQUAL_STRING("ok", cmd("enable").c_str());
    run(150);
    TEST_ASSERT_TRUE_MESSAGE(g.bridge, "bridge did not come on");
    run(350);
    TEST_ASSERT_TRUE_MESSAGE(statusHas("\"state\":\"holding\""), "motor did not reach holding");
  }
};

int indexOf(const char* event, int from = 0) {
  for (size_t i = static_cast<size_t>(from); i < g.events.size(); ++i)
    if (g.events[i] == event) return static_cast<int>(i);
  return -1;
}

void expectNoViolations() {
  for (const std::string& v : g.violations) TEST_FAIL_MESSAGE(v.c_str());
}

bool startsWith(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

}  // namespace

void setUp() { g = sim::Board(); }
void tearDown() { expectNoViolations(); }

static void test_5v_supply_keeps_everything_off() {
  Rig r;
  r.run(2000);
  TEST_ASSERT_FALSE(g.vmot_en);
  TEST_ASSERT_FALSE(g.out_en);
  TEST_ASSERT_FALSE(g.sleepn);
  TEST_ASSERT_FALSE(g.bridge);
  TEST_ASSERT_EQUAL(0, g.spi_count);  // a sleeping driver is never talked to
  TEST_ASSERT_TRUE(r.statusHas("\"state\":\"no_supply\""));
  TEST_ASSERT_TRUE(startsWith(r.cmd("enable"), "err no 20 V supply"));
  TEST_ASSERT_TRUE(startsWith(r.cmd("move 90"), "err motor is not enabled"));
  r.cmd("out on");
  g.cc1_mV = 1717;  // a sink is attached, but there is no 20 V to pass on
  r.run(1000);
  TEST_ASSERT_FALSE(g.out_en);
  TEST_ASSERT_TRUE(g.events.empty());
}

static void test_enable_sequence() {
  Rig r;
  r.charger();
  TEST_ASSERT_TRUE(r.statusHas("\"state\":\"idle\""));
  TEST_ASSERT_FALSE(g.vmot_en);  // 20 V alone does not switch the motor rail on

  TEST_ASSERT_EQUAL_STRING("ok", r.cmd("enable").c_str());
  r.run(150);
  TEST_ASSERT_TRUE(g.bridge);
  // The rotor has just pulled into a full step. Until the position has been reloaded
  // from the encoder, moves are refused, so none can start from a stale position.
  TEST_ASSERT_TRUE(r.statusHas("\"state\":\"starting\""));
  TEST_ASSERT_TRUE(startsWith(r.cmd("move 90"), "err motor is still starting"));
  TEST_ASSERT_TRUE(startsWith(r.cmd("vel 60"), "err motor is still starting"));
  r.run(350);
  TEST_ASSERT_DOUBLE_WITHIN(4.0, g.rotor, sim::xActual());  // position reloaded: pull-in included

  // Order: rail, then SLEEPN, then SPI, then the bridge.
  const int a = indexOf("vmot_en=1"), b = indexOf("sleepn=1"), c = indexOf("bridge=1");
  TEST_ASSERT_TRUE(a >= 0 && b > a && c > b);
  TEST_ASSERT_GREATER_OR_EQUAL(10, g.t_sleepn - g.t_vmot_en);
  TEST_ASSERT_GREATER_OR_EQUAL(3, g.t_first_spi - g.t_sleepn);   // 2.5 ms wake time
  TEST_ASSERT_TRUE(g.t_bridge > g.t_first_spi);

  // What the driver was told (design review rule 4).
  TEST_ASSERT_EQUAL(2, g.reg[reg::DRV_CONF] & 3);                 // 3 A range
  TEST_ASSERT_EQUAL(181, g.reg[reg::GLOBAL_SCALER]);              // 71 %
  TEST_ASSERT_EQUAL(31, (g.reg[reg::IHOLD_IRUN] >> 8) & 0x1F);
  TEST_ASSERT_EQUAL(0, g.reg[reg::GSTAT]);                        // flags cleared
  TEST_ASSERT_EQUAL(kModePosition, g.reg[reg::RAMPMODE]);
  // The overvoltage threshold is back at 23 V after the self-test.
  TEST_ASSERT_INT_WITHIN(20, 23000, supplyAdcTo_mV(g.reg[reg::OTW_OV_VTH] & 0x1FFF));
  const std::string st = r.cmd("status");
  TEST_ASSERT_NOT_NULL(strstr(st.c_str(), "\"state\":\"holding\""));
  TEST_ASSERT_NULL(strstr(st.c_str(), "ov_unverified"));
  TEST_ASSERT_NOT_NULL(strstr(st.c_str(), "\"driver\":\"0x40\""));
  TEST_ASSERT_EQUAL(0, g.v);
}

static void test_ov_polarity_is_learned_either_way() {
  for (int idle : {0, 1}) {
    g = sim::Board();
    g.ov_idle = idle;
    Rig r;
    r.charger();
    r.enable();
    TEST_ASSERT_FALSE(r.statusHas("ov_unverified"));
    r.run(500);
    TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"none\""));
    // Braking lifts VMOT over the 23 V threshold: the OV pin flips, whatever its polarity.
    g.vmot_lift_mV = 3100;
    r.run(3);
    TEST_ASSERT_FALSE(g.bridge);
    TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"overvoltage\""));
    g.vmot_lift_mV = 0;
    expectNoViolations();
  }
  // An OV output that never moves is reported and then ignored; the ADC still guards.
  g = sim::Board();
  g.ov_dead = true;
  Rig r;
  r.charger();
  r.enable();
  TEST_ASSERT_TRUE(r.statusHas("ov_unverified"));
  g.vmot_lift_mV = 3100;
  r.run(3);
  TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"overvoltage\""));
}

static void test_position_move_velocity_and_stop() {
  Rig r;
  r.charger();
  r.enable();
  r.run(500);  // rotor pull-in and position reload
  const int32_t x0 = sim::xActual();

  TEST_ASSERT_TRUE(startsWith(r.cmd("move 360"), "ok"));
  r.run(50);
  TEST_ASSERT_TRUE(r.statusHas("\"state\":\"moving\""));
  r.run(3000);
  TEST_ASSERT_EQUAL(51200, sim::xActual());
  TEST_ASSERT_TRUE(r.statusHas("\"state\":\"holding\""));
  TEST_ASSERT_TRUE(r.statusHas("\"pos_deg\":360.00"));
  (void)x0;

  TEST_ASSERT_TRUE(startsWith(r.cmd("movr -90"), "ok target 270.00"));
  r.run(2000);
  TEST_ASSERT_EQUAL(38400, sim::xActual());

  // Velocity mode: 60 rpm is one turn per second.
  TEST_ASSERT_EQUAL_STRING("ok", r.cmd("vel 60").c_str());
  r.run(2000);
  TEST_ASSERT_DOUBLE_WITHIN(60.0, 51200.0, g.v);
  TEST_ASSERT_EQUAL(kModeVelPos, g.reg[reg::RAMPMODE]);
  TEST_ASSERT_EQUAL_STRING("ok", r.cmd("vel -30").c_str());
  r.run(2000);
  TEST_ASSERT_DOUBLE_WITHIN(60.0, -25600.0, g.v);
  TEST_ASSERT_TRUE(startsWith(r.cmd("vel 301"), "err above vmax"));

  // Stop ramps down, then holds where it came to rest, back in position mode.
  TEST_ASSERT_EQUAL_STRING("ok", r.cmd("stop").c_str());
  r.run(20);
  TEST_ASSERT_TRUE(g.v != 0);  // still ramping, not an abrupt stop
  r.run(2000);
  TEST_ASSERT_EQUAL(0, g.v);
  TEST_ASSERT_EQUAL(kModePosition, g.reg[reg::RAMPMODE]);
  TEST_ASSERT_EQUAL(sim::xActual(), sim::xTarget());
  TEST_ASSERT_TRUE(r.statusHas("\"state\":\"holding\""));
  // A relative move after velocity mode starts from where the motor is.
  const int32_t here = sim::xActual();
  r.cmd("movr 90");
  r.run(2000);
  TEST_ASSERT_EQUAL(here + 12800, sim::xActual());
  TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"none\""));
  TEST_ASSERT_FALSE(r.statusHas("lost_steps"));
}

static void test_disable_while_moving_ramps_down_first() {
  Rig r;
  r.charger();
  r.enable();
  r.cmd("vel 240");
  r.run(1500);
  g.events.clear();
  TEST_ASSERT_EQUAL_STRING("ok", r.cmd("disable").c_str());
  r.run(30);
  TEST_ASSERT_TRUE(g.bridge);  // still driving the motor to a stop
  r.run(3000);
  TEST_ASSERT_FALSE(g.bridge);
  TEST_ASSERT_FALSE(g.sleepn);
  TEST_ASSERT_FALSE(g.vmot_en);
  // Off order: bridge, SLEEPN, rail.
  const int a = indexOf("bridge=0"), b = indexOf("sleepn=0"), c = indexOf("vmot_en=0");
  TEST_ASSERT_TRUE(a >= 0 && b > a && c > b);
  TEST_ASSERT_TRUE(r.statusHas("\"state\":\"idle\""));
}

static void test_every_enable_configures_the_driver_again() {
  Rig r;
  r.charger();
  r.enable();
  r.run(500);
  r.cmd("move 720");
  r.run(4000);
  const double rotor = g.rotor;
  for (int cycle = 2; cycle <= 4; ++cycle) {
    r.cmd("disable");
    r.run(200);
    TEST_ASSERT_FALSE(g.vmot_en);
    r.enable();
    TEST_ASSERT_EQUAL(cycle, g.wakes);                 // the chip really lost its registers
    TEST_ASSERT_EQUAL(181, g.reg[reg::GLOBAL_SCALER]);  // and got them back
    TEST_ASSERT_EQUAL(2, g.reg[reg::DRV_CONF] & 3);
    r.run(500);
    // The position survives the power cycle: it is reloaded from the encoder.
    TEST_ASSERT_DOUBLE_WITHIN(8.0, g.rotor, sim::xActual());
    TEST_ASSERT_DOUBLE_WITHIN(400.0, rotor, g.rotor);
    TEST_ASSERT_FALSE(r.statusHas("lost_steps"));
  }
}

static void test_braking_guard_hold_resume_and_fault() {
  Rig r;
  r.charger();
  r.enable();
  r.cmd("vel 300");
  r.run(1500);
  const uint32_t amax_before = g.reg[reg::AMAX];
  r.cmd("stop");
  r.run(20);

  // VMOT reaches 22.1 V while braking: deceleration is suspended at once.
  g.vmot_lift_mV = 2100;
  r.run(2);
  TEST_ASSERT_EQUAL(kModeHold, g.reg[reg::RAMPMODE]);
  const double v_held = g.v;
  r.run(50);
  TEST_ASSERT_EQUAL_DOUBLE(v_held, g.v);  // coasting, not braking
  TEST_ASSERT_TRUE(r.statusHas("regen_limited"));

  // VMOT recovers: braking resumes at half the rate.
  g.vmot_lift_mV = 0;
  r.run(2);
  TEST_ASSERT_NOT_EQUAL(kModeHold, g.reg[reg::RAMPMODE]);
  TEST_ASSERT_UINT32_WITHIN(amax_before / 20, amax_before / 2, g.reg[reg::AMAX]);
  r.run(4000);
  TEST_ASSERT_EQUAL(0, g.v);
  TEST_ASSERT_TRUE(r.statusHas("\"state\":\"holding\""));
  TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"none\""));

  // 23 V is a fault: bridge off in the same millisecond, rail off, latched.
  r.cmd("vel 300");
  r.run(1000);
  g.vmot_lift_mV = 3000;
  r.run(1);
  TEST_ASSERT_FALSE(g.bridge);
  TEST_ASSERT_FALSE(g.vmot_en);
  g.vmot_lift_mV = 0;
  r.run(100);
  TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"overvoltage\""));
  TEST_ASSERT_TRUE(startsWith(r.cmd("enable"), "err fault overvoltage"));
  r.run(500);
  TEST_ASSERT_FALSE(g.vmot_en);
  TEST_ASSERT_EQUAL_STRING("ok", r.cmd("clear").c_str());
  r.run(100);
  TEST_ASSERT_FALSE(g.vmot_en);  // clearing does not switch anything on by itself
  r.enable();
}

static void test_braking_guard_timeout() {
  Rig r;
  r.charger();
  r.enable();
  r.cmd("vel 300");
  r.run(1500);
  g.vmot_lift_mV = 2200;  // stays high although deceleration is suspended
  r.run(300);
  TEST_ASSERT_FALSE(g.bridge);
  TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"regen_timeout\""));
}

static void test_efuse_fault_line() {
  Rig r;
  r.charger();
  r.enable();
  r.cmd("vel 300");
  r.run(1000);

  // FLTn low with VMOT above VBUS is reverse-current blocking during braking: not a fault.
  g.vmot_flt = true;
  g.vmot_lift_mV = 800;
  r.run(1000);
  g.vmot_lift_mV = 0;
  r.run(500);
  TEST_ASSERT_TRUE(g.bridge);
  TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"none\""));
  g.vmot_flt = false;
  r.run(100);

  // FLTn low with VMOT sagging is the eFuse limiting or shutting down.
  g.vmot_flt = true;
  g.vmot_sag_mV = 3000;
  r.run(60);
  TEST_ASSERT_FALSE(g.bridge);
  TEST_ASSERT_FALSE(g.vmot_en);
  TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"vmot_efuse\""));
}

static void test_supply_loss_and_dead_rail() {
  {
    Rig r;
    r.charger();
    r.enable();
    g.vbus_mV = 5000;  // charger falls back to 5 V
    g.pd_contract = false;
    r.run(30);
    TEST_ASSERT_FALSE(g.bridge);
    TEST_ASSERT_FALSE(g.sleepn);
    TEST_ASSERT_FALSE(g.vmot_en);
    TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"vbus_lost\""));
    // 20 V coming back does not restart the motor.
    g.vbus_mV = 20000;
    r.run(1000);
    TEST_ASSERT_FALSE(g.vmot_en);
    expectNoViolations();
  }
  g = sim::Board();
  g.vmot_stuck_low = true;
  Rig r;
  r.charger();
  r.cmd("enable");
  r.run(300);
  TEST_ASSERT_FALSE(g.vmot_en);
  TEST_ASSERT_FALSE(g.sleepn);  // never raised: VMOT did not come up
  TEST_ASSERT_EQUAL(0, g.spi_count);
  TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"rail_timeout\""));
}

static void test_driver_missing_reset_and_errors() {
  {
    g.tmc_fitted = false;
    Rig r;
    r.charger();
    r.cmd("enable");
    r.run(300);
    TEST_ASSERT_FALSE(g.bridge);
    TEST_ASSERT_FALSE(g.vmot_en);
    TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"driver_comm\""));
    g.violations.clear();  // the fake flags the probe of the absent chip; that access is intended
  }
  {
    g = sim::Board();
    Rig r;
    r.charger();
    r.enable();
    r.run(200);
    sim::tmcReset();  // the driver browns out and comes back with empty registers
    r.run(20);
    TEST_ASSERT_FALSE(g.bridge);
    TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"driver_reset\""));
    expectNoViolations();
  }
  {
    g = sim::Board();
    Rig r;
    r.charger();
    r.enable();
    g.reg[reg::DRV_STATUS] = kDrvS2ga;  // short to ground on phase A
    r.run(150);
    TEST_ASSERT_FALSE(g.bridge);
    TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"driver_error\""));
    expectNoViolations();
  }
  {
    g = sim::Board();
    Rig r;
    r.charger();
    r.enable();
    g.reg[reg::DRV_STATUS] = kDrvOt;
    r.run(150);
    TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"overtemp\""));
    expectNoViolations();
  }
  // A GSTAT flag that cannot be cleared, with DIAG0 low for a harmless reason (a ramp
  // event): start-up must succeed and nothing may trip.
  g = sim::Board();
  g.gstat_sticky = kGstatVmUvlo;
  g.diag0_low = true;
  Rig r;
  r.charger();
  r.enable();
  r.cmd("move 90");
  r.run(2000);
  TEST_ASSERT_TRUE(g.bridge);
  TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"none\""));
  TEST_ASSERT_EQUAL(12800, sim::xActual());
}

static void test_out_port() {
  Rig r;
  r.charger();
  g.cc1_mV = 1717;  // the next unit is already plugged in
  r.run(1000);
  TEST_ASSERT_FALSE(g.out_en);  // not armed

  TEST_ASSERT_TRUE(startsWith(r.cmd("out on"), "ok"));
  r.run(100);
  TEST_ASSERT_FALSE(g.out_en);  // debounce
  r.run(100);
  TEST_ASSERT_TRUE(g.out_en);
  TEST_ASSERT_TRUE(r.statusHas("\"state\":\"on\""));

  // Unplugged: off within the detach debounce.
  g.cc1_mV = 3300;
  r.run(60);
  TEST_ASSERT_FALSE(g.out_en);
  // Plugged in the other way round: on again.
  g.cc2_mV = 1717;
  r.run(250);
  TEST_ASSERT_TRUE(g.out_en);

  // The motor rail faulting does not cut power to the units downstream.
  r.enable();
  g.reg[reg::DRV_STATUS] = kDrvS2ga;
  r.run(150);
  TEST_ASSERT_FALSE(g.vmot_en);
  TEST_ASSERT_TRUE(g.out_en);
  r.cmd("clear");

  // OUT eFuse fault: off, it stays off and keeps saying why, until "out on" is sent again.
  g.out_flt = true;
  r.run(50);
  TEST_ASSERT_FALSE(g.out_en);
  g.out_flt = false;
  r.run(2000);
  TEST_ASSERT_FALSE(g.out_en);
  TEST_ASSERT_TRUE(r.statusHas("\"state\":\"fault\",\"reason\":\"efuse_fault\""));
  r.cmd("clear");  // "clear" is for the motor rail; it does not re-enable a faulted port
  r.run(500);
  TEST_ASSERT_FALSE(g.out_en);
  r.cmd("out on");
  r.run(250);
  TEST_ASSERT_TRUE(g.out_en);

  // Losing the 20 V supply switches OUT off; "out off" does too.
  g.vbus_mV = 5000;
  r.run(20);
  TEST_ASSERT_FALSE(g.out_en);
  g.vbus_mV = 20000;
  r.run(400);
  TEST_ASSERT_TRUE(g.out_en);
  r.cmd("out off");
  r.run(20);
  TEST_ASSERT_FALSE(g.out_en);
}

static void test_out_port_respects_the_budget() {
  Rig r;
  r.charger(1000);  // a 20 W source: enough for this unit's motor, not for a second unit
  g.cc1_mV = 1717;
  r.cmd("out on");
  r.run(1000);
  TEST_ASSERT_FALSE(g.out_en);
  TEST_ASSERT_TRUE(r.statusHas("\"reason\":\"budget\""));
  r.enable();  // the motor itself is fine
  TEST_ASSERT_EQUAL(181, g.reg[reg::GLOBAL_SCALER]);

  // A chained unit: 20 V but no PD contract. It assumes 1 A until told otherwise.
  g = sim::Board();
  g.vbus_mV = 20000;
  g.cc1_mV = 1717;
  Rig c;
  c.run(600);
  TEST_ASSERT_TRUE(c.statusHas("no_pd_info"));
  c.cmd("out on");
  c.run(500);
  TEST_ASSERT_FALSE(g.out_en);
  TEST_ASSERT_TRUE(startsWith(c.cmd("set budget 2000"), "ok budget=2000"));
  c.run(500);
  TEST_ASSERT_TRUE(g.out_en);
  TEST_ASSERT_FALSE(c.statusHas("no_pd_info"));
}

static void test_motor_current_follows_the_budget() {
  Rig r;
  r.charger(400);  // 8 W
  r.enable();
  // About 775 mA fits (see test_power): the 2 A range, scaled down.
  TEST_ASSERT_TRUE(r.statusHas("current_derated"));
  const uint32_t range = g.reg[reg::DRV_CONF] & 3;
  const uint32_t gs = g.reg[reg::GLOBAL_SCALER];
  const double rms = fullScalePeak_mA(static_cast<uint8_t>(range), 15000) / std::sqrt(2.0) *
                     (gs == 0 ? 256 : gs) / 256.0;
  TEST_ASSERT_DOUBLE_WITHIN(40.0, 775.0, rms);

  // A source too small for any motor current: refused, with the reason.
  g = sim::Board();
  Rig s;
  s.charger(100);
  TEST_ASSERT_TRUE(startsWith(s.cmd("enable"), "err supply budget"));
  s.run(200);
  TEST_ASSERT_FALSE(g.vmot_en);
}

static void test_shrinking_budget_derates_the_motor_before_cutting_downstream() {
  Rig r;
  r.charger(3000);
  g.cc1_mV = 1717;
  r.cmd("out on");
  r.run(300);
  r.enable();
  TEST_ASSERT_TRUE(g.out_en);
  TEST_ASSERT_EQUAL(181, g.reg[reg::GLOBAL_SCALER]);

  // The source drops to 1 A: the downstream unit keeps its 650 mA, the motor gives way.
  g.pd_mA = 1000;
  r.run(700);
  TEST_ASSERT_TRUE(g.out_en);
  TEST_ASSERT_TRUE(g.bridge);
  TEST_ASSERT_TRUE(r.statusHas("current_derated"));
  TEST_ASSERT_LESS_THAN(181, g.reg[reg::GLOBAL_SCALER]);
  TEST_ASSERT_GREATER_OR_EQUAL(32, g.reg[reg::GLOBAL_SCALER]);

  // Down to 0.7 A: not even logic plus the reserve fit. OUT goes off and the motor gets
  // its current back.
  g.pd_mA = 700;
  r.run(700);
  TEST_ASSERT_FALSE(g.out_en);
  TEST_ASSERT_TRUE(r.statusHas("\"reason\":\"budget\""));
  TEST_ASSERT_TRUE(g.bridge);
  TEST_ASSERT_EQUAL(181, g.reg[reg::GLOBAL_SCALER]);
  TEST_ASSERT_FALSE(r.statusHas("current_derated"));

  // Back to 3 A: OUT returns by itself, because it is still armed and the sink is there.
  g.pd_mA = 3000;
  r.run(900);
  TEST_ASSERT_TRUE(g.out_en);
}

static void test_no_motion_commands_while_disabling() {
  Rig r;
  r.charger();
  r.enable();
  r.cmd("vel 240");
  r.run(1500);
  g.button = true;  // the local stop button
  r.run(100);
  g.button = false;
  r.run(20);
  TEST_ASSERT_TRUE(g.bridge);  // ramping down
  // A host that keeps sending commands must not be able to undo the stop.
  TEST_ASSERT_TRUE(startsWith(r.cmd("vel 240"), "err motor is being disabled"));
  TEST_ASSERT_TRUE(startsWith(r.cmd("move 3600"), "err motor is being disabled"));
  TEST_ASSERT_TRUE(startsWith(r.cmd("movr 10"), "err motor is being disabled"));
  TEST_ASSERT_TRUE(startsWith(r.cmd("enable"), "err motor is being disabled"));
  r.run(3000);
  TEST_ASSERT_FALSE(g.bridge);
  TEST_ASSERT_FALSE(g.vmot_en);
  r.enable();  // afterwards it can be enabled again
}

static void test_clear_during_a_braking_hold_does_not_strand_the_motor() {
  Rig r;
  r.charger();
  r.enable();
  r.cmd("vel 300");
  r.run(1500);
  r.cmd("stop");
  r.run(20);
  g.vmot_lift_mV = 2100;
  r.run(2);
  TEST_ASSERT_EQUAL(kModeHold, g.reg[reg::RAMPMODE]);
  TEST_ASSERT_EQUAL_STRING("ok", r.cmd("clear").c_str());  // arrives in the middle of the hold
  g.vmot_lift_mV = 0;
  r.run(5);
  TEST_ASSERT_NOT_EQUAL(kModeHold, g.reg[reg::RAMPMODE]);
  r.run(5000);
  TEST_ASSERT_EQUAL(0, g.v);
  TEST_ASSERT_TRUE(r.statusHas("\"state\":\"holding\""));
  TEST_ASSERT_TRUE(r.statusHas("regen_limited"));  // still limited: the motor was moving at "clear"
  r.cmd("clear");  // at standstill the learned limit is dropped
  TEST_ASSERT_FALSE(r.statusHas("regen_limited"));
  r.cmd("move 0");
  r.run(4000);
  TEST_ASSERT_EQUAL(0, sim::xActual());
}

static void test_current_raised_just_before_a_move_is_completed_afterwards() {
  Rig r;
  r.charger();
  r.cmd("set current 1000");
  r.enable();
  TEST_ASSERT_EQUAL(1, g.reg[reg::DRV_CONF] & 3);  // 1000 mA fits the 2 A range (1131 mA with 15k)
  // More current, and a move in the same instant: the range must not change while moving.
  r.cmd("set current 1500");
  r.cmd("move 3600");
  r.run(300);
  TEST_ASSERT_EQUAL(1, g.reg[reg::DRV_CONF] & 3);
  TEST_ASSERT_EQUAL(0, g.reg[reg::GLOBAL_SCALER]);  // meanwhile: all that range gives
  r.run(6000);
  TEST_ASSERT_EQUAL(0, g.v);
  r.run(50);
  TEST_ASSERT_EQUAL(2, g.reg[reg::DRV_CONF] & 3);   // completed at standstill
  TEST_ASSERT_INT_WITHIN(2, 226, g.reg[reg::GLOBAL_SCALER]);  // 1500 / 1697 * 256
  TEST_ASSERT_NOT_NULL(strstr(r.cmd("status").c_str(), "\"current_ma\":1498"));
}

static void test_position_is_kept_when_the_driver_dies() {
  g.enc_fitted = false;  // no encoder to fall back on
  Rig r;
  r.charger();
  r.enable();
  r.cmd("move 90");
  r.run(2000);
  g.tmc_fitted = false;  // SDO reads all ones from now on
  r.run(30);
  TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"driver_comm\""));
  TEST_ASSERT_TRUE(r.statusHas("\"pos_deg\":90.00"));  // not what the dead bus "read"

  g = sim::Board();
  g.enc_fitted = false;
  Rig q;
  q.charger();
  q.enable();
  q.cmd("move 90");
  q.run(2000);
  sim::tmcReset();  // registers gone, XACTUAL reads 0
  q.run(30);
  TEST_ASSERT_TRUE(q.statusHas("\"fault\":\"driver_reset\""));
  TEST_ASSERT_TRUE(q.statusHas("\"pos_deg\":90.00"));
}

static void test_enable_does_not_wait_for_the_supply_to_come_back() {
  Rig r;
  r.charger();
  TEST_ASSERT_EQUAL_STRING("ok", r.cmd("enable").c_str());
  g.vbus_mV = 5000;  // gone before the rail state machine saw the request
  g.pd_contract = false;
  r.run(500);
  TEST_ASSERT_FALSE(g.vmot_en);
  g.vbus_mV = 20000;  // back: the old request must not start the motor now
  g.pd_contract = true;
  r.run(3000);
  TEST_ASSERT_FALSE(g.vmot_en);
  TEST_ASSERT_TRUE(r.statusHas("\"state\":\"idle\""));
  r.enable();
}

static void test_reboot_while_moving_stops_the_motor_first() {
  Rig r;
  r.charger();
  r.enable();
  r.cmd("vel 300");
  r.run(1500);
  g.events.clear();
  TEST_ASSERT_TRUE(startsWith(r.cmd("reboot"), "ok"));
  r.run(300);
  TEST_ASSERT_FALSE(g.restarted);  // still ramping down: 300 rpm at 600 rpm/s takes 0.5 s
  TEST_ASSERT_TRUE(g.bridge);
  TEST_ASSERT_TRUE(g.v != 0);
  r.run(3000);
  TEST_ASSERT_TRUE(g.restarted);
  TEST_ASSERT_FALSE(g.bridge);
  TEST_ASSERT_FALSE(g.vmot_en);
  const int a = indexOf("bridge=0"), b = indexOf("sleepn=0"), c = indexOf("vmot_en=0");
  TEST_ASSERT_TRUE(a >= 0 && b > a && c > b);
}

static void test_budget_too_small_disables_once_and_cleanly() {
  Rig r;
  r.charger();
  r.enable();
  g.pd_mA = 100;  // the source renegotiates to almost nothing
  r.run(700);
  TEST_ASSERT_FALSE(g.vmot_en);
  TEST_ASSERT_TRUE(r.statusHas("\"state\":\"idle\""));
  TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"none\""));
  TEST_ASSERT_TRUE(startsWith(r.cmd("enable"), "err supply budget"));
}

static void test_ov_unverified_survives_clear() {
  g.ov_dead = true;
  Rig r;
  r.charger();
  r.enable();
  TEST_ASSERT_TRUE(r.statusHas("ov_unverified"));
  r.cmd("clear");
  r.run(20);
  TEST_ASSERT_TRUE(r.statusHas("ov_unverified"));  // still true, so still reported
  r.cmd("disable");
  r.run(200);
  TEST_ASSERT_FALSE(r.statusHas("ov_unverified"));  // nothing to verify with the driver off
}

static void test_lost_steps_are_detected() {
  Rig r;
  r.charger();
  r.enable();
  r.run(500);
  r.cmd("move 3600");
  r.run(500);
  g.rotor_stalled = true;  // the shaft is held
  r.run(200);
  TEST_ASSERT_TRUE(r.statusHas("lost_steps"));
  r.run(3000);
  TEST_ASSERT_EQUAL(0, g.v);                   // the move was abandoned
  TEST_ASSERT_TRUE(sim::xActual() < 512000);
  TEST_ASSERT_TRUE(g.bridge);                  // a warning, not a fault
  g.rotor_stalled = false;
  g.rotor_offset = g.rotor - g.x;              // the rotor stays where it slipped to

  // "sync" reloads the commanded position from the encoder and clears the warning.
  TEST_ASSERT_EQUAL_STRING("ok", r.cmd("sync").c_str());
  TEST_ASSERT_DOUBLE_WITHIN(8.0, g.rotor, sim::xActual());
  r.run(200);
  TEST_ASSERT_FALSE(r.statusHas("lost_steps"));
  r.cmd("movr 90");
  r.run(2000);
  TEST_ASSERT_FALSE(r.statusHas("lost_steps"));
}

static void test_wrong_encoder_direction_is_caught_and_fixable() {
  g.enc_dir = -1;
  Rig r;
  r.charger();
  r.enable();
  r.run(500);
  r.cmd("move 90");
  r.run(1500);
  TEST_ASSERT_TRUE(r.statusHas("lost_steps"));  // encoder runs backwards: looks like slipping
  r.run(2000);
  TEST_ASSERT_TRUE(startsWith(r.cmd("set encdir -1"), "ok encdir=-1"));
  TEST_ASSERT_EQUAL(1, g.saves);
  r.cmd("clear");
  r.cmd("move 0");
  r.run(2000);
  r.cmd("move 180");
  r.run(2000);
  TEST_ASSERT_FALSE(r.statusHas("lost_steps"));
}

static void test_without_an_encoder_the_motor_still_runs() {
  g.enc_fitted = false;
  Rig r;
  r.charger();
  TEST_ASSERT_TRUE(r.statusHas("encoder_invalid"));
  r.enable();
  r.cmd("move 90");
  r.run(2000);
  TEST_ASSERT_EQUAL(12800, sim::xActual());
  TEST_ASSERT_TRUE(startsWith(r.cmd("sync"), "err no valid encoder"));
  // Without an encoder the position is carried over a power cycle from the last reading.
  r.cmd("disable");
  r.run(200);
  r.enable();
  TEST_ASSERT_EQUAL(12800, sim::xActual());
}

static void test_encoder_dropout_and_return() {
  Rig r;
  r.charger();
  r.enable();
  r.run(500);
  r.cmd("vel 120");
  r.run(1000);
  g.enc_fitted = false;  // cable off for a second and a half: three turns go unseen
  r.run(1500);
  TEST_ASSERT_TRUE(r.statusHas("encoder_invalid"));
  g.enc_fitted = true;
  r.run(500);
  TEST_ASSERT_FALSE(r.statusHas("encoder_invalid"));
  TEST_ASSERT_FALSE(r.statusHas("lost_steps"));  // neither the drop-out nor the return looks like slipping
  TEST_ASSERT_TRUE(g.bridge);
  TEST_ASSERT_DOUBLE_WITHIN(60.0, 102400.0, g.v);  // and the motor kept running

  // At the next standstill the encoder is tied to the commanded position again, and
  // the lost-step check works as before.
  r.cmd("stop");
  r.run(2000);
  r.cmd("movr 180");
  r.run(2000);
  TEST_ASSERT_FALSE(r.statusHas("lost_steps"));
  r.cmd("movr 3600");
  r.run(300);
  g.rotor_stalled = true;
  r.run(300);
  TEST_ASSERT_TRUE(r.statusHas("lost_steps"));
}

static void test_button() {
  Rig r;
  r.charger();
  r.enable();
  r.cmd("vel 120");
  r.run(1000);
  g.button = true;  // short press: the local stop
  r.run(100);
  g.button = false;
  r.run(3000);
  TEST_ASSERT_FALSE(g.bridge);
  TEST_ASSERT_FALSE(g.vmot_en);

  // In a fault, a short press clears it.
  r.enable();
  g.reg[reg::DRV_STATUS] = kDrvOt;
  r.run(150);
  TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"overtemp\""));
  g.button = true;
  r.run(100);
  g.button = false;
  r.run(50);
  TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"none\""));
  TEST_ASSERT_FALSE(g.vmot_en);

  // Held for 3 s: the Wi-Fi network is forgotten, once.
  g.button = true;
  r.run(3500);
  g.button = false;
  r.run(50);
  TEST_ASSERT_EQUAL(1, g.wifi_forgets);
}

static void test_settings_zero_and_reboot() {
  Rig r;
  r.charger();
  r.enable();
  r.run(500);
  r.cmd("move 45");
  TEST_ASSERT_TRUE(startsWith(r.cmd("set vmax 600"), "err stop the motor first"));
  r.run(2000);
  TEST_ASSERT_TRUE(startsWith(r.cmd("set shaft 1"), "err disable the motor first"));
  TEST_ASSERT_TRUE(startsWith(r.cmd("set current 5000"), "err current must be 200 to 1700"));
  TEST_ASSERT_TRUE(startsWith(r.cmd("set nonsense 1"), "err unknown key"));

  // A lower run current reaches the driver without a restart.
  TEST_ASSERT_TRUE(startsWith(r.cmd("set current 600"), "ok current=600"));
  r.run(50);
  TEST_ASSERT_EQUAL(1, g.reg[reg::DRV_CONF] & 3);
  TEST_ASSERT_INT_WITHIN(2, 136, g.reg[reg::GLOBAL_SCALER]);
  TEST_ASSERT_NOT_NULL(strstr(r.cmd("get").c_str(), "current=600"));

  TEST_ASSERT_EQUAL_STRING("ok", r.cmd("zero").c_str());
  TEST_ASSERT_EQUAL(0, sim::xActual());
  r.run(200);
  TEST_ASSERT_TRUE(r.statusHas("\"pos_deg\":0.00"));
  TEST_ASSERT_FALSE(r.statusHas("lost_steps"));

  // Reboot switches everything off before restarting.
  g.cc1_mV = 1717;
  r.cmd("out on");
  r.run(300);
  TEST_ASSERT_TRUE(g.out_en);
  TEST_ASSERT_TRUE(startsWith(r.cmd("reboot"), "ok"));
  r.run(1000);
  TEST_ASSERT_TRUE(g.restarted);
  TEST_ASSERT_FALSE(g.bridge);
  TEST_ASSERT_FALSE(g.sleepn);
  TEST_ASSERT_FALSE(g.vmot_en);
  TEST_ASSERT_FALSE(g.out_en);
}

static void test_millisecond_counter_wrap() {
  g.now = 0xFFFFFFFFu - 2500;  // the 32-bit millisecond counter wraps mid-test (49.7 days)
  Rig r;
  r.charger();
  r.enable();
  r.run(500);
  r.cmd("move 360");
  r.run(3000);
  TEST_ASSERT_TRUE(g.now < 100000);  // wrapped
  TEST_ASSERT_EQUAL(51200, sim::xActual());
  TEST_ASSERT_TRUE(r.statusHas("\"state\":\"holding\""));
  g.cc1_mV = 1717;
  r.cmd("out on");
  r.run(300);
  TEST_ASSERT_TRUE(g.out_en);
  r.cmd("disable");
  r.run(200);
  TEST_ASSERT_FALSE(g.vmot_en);
  r.enable();
}

static void test_status_fits_its_buffer() {
  Rig r;
  r.charger();
  g.cc1_mV = 1717;
  r.cmd("out on");
  r.enable();
  r.run(500);
  const std::string st = r.cmd("status");
  TEST_ASSERT_TRUE(st.size() > 400);
  TEST_ASSERT_TRUE(st.size() < controller::kReplySize - 400);  // room for every warning at once
  TEST_ASSERT_EQUAL('{', st.front());
  TEST_ASSERT_EQUAL('}', st.back());
  TEST_ASSERT_EQUAL(std::count(st.begin(), st.end(), '{'), std::count(st.begin(), st.end(), '}'));
  TEST_ASSERT_EQUAL(0, std::count(st.begin(), st.end(), '"') % 2);
  // A reply buffer that is too small is truncated, never overrun.
  char tiny[32];
  std::memset(tiny, 'x', sizeof(tiny));
  r.ctl.handle("status", tiny, 16, g.now);
  TEST_ASSERT_EQUAL(15, std::strlen(tiny));
  TEST_ASSERT_EQUAL('x', tiny[16]);
}

// Random commands and random board events for about ten simulated minutes per seed.
// The simulated pins check the ordering rules on every edge (see the hal functions
// above); here the standing invariants are checked after every action, and at the end
// the unit must still be recoverable with "clear" and "enable".
static void test_random_commands_and_faults_never_break_the_rules() {
  static const char* const kCommands[] = {
      "enable", "enable", "disable", "stop", "clear", "status", "zero", "sync", "out on",
      "out off", "move 0", "move 720", "move -3600", "movr 45", "vel 300", "vel -120", "vel 0",
      "set current 600", "set current 1200", "set decel 200", "set decel 5000", "set hold 20",
      "set inertia 20000", "set budget 500", "set budget 0", "set chain 2", "pd", "get", "bogus",
  };
  for (uint32_t seed = 1; seed <= 6; ++seed) {
    g = sim::Board();
    g.now = seed * 0x3FFFFFFFu;  // different phases of the millisecond counter, wrap included
    uint32_t rng = seed * 2654435761u;
    auto rnd = [&rng](uint32_t n) {
      rng = rng * 1664525u + 1013904223u;
      return (rng >> 8) % n;
    };
    Rig r;
    r.charger();
    uint32_t low_supply_ms = 0;

    for (int action = 0; action < 2500; ++action) {
      switch (rnd(24)) {
        case 0:  g.vbus_mV = 5000; g.pd_contract = false; break;       // charger renegotiates
        case 1:  g.vbus_mV = 20000; g.pd_contract = true; break;
        case 2:  g.vbus_mV = 19000 + static_cast<int32_t>(rnd(2200)); break;
        case 3:  g.pd_mA = 500 * static_cast<int32_t>(1 + rnd(6)); break;
        case 4:  g.cc1_mV = 1717; g.cc2_mV = 3300; break;              // sink attached
        case 5:  g.cc1_mV = 3300; g.cc2_mV = 3300; break;              // removed
        case 6:  g.cc1_mV = 1717; g.cc2_mV = 1717; break;              // debug accessory
        case 7:  g.vmot_lift_mV = 0; break;
        case 8:  g.vmot_lift_mV = 300 + static_cast<int32_t>(rnd(3200)); break;  // braking
        case 9:  g.vmot_sag_mV = rnd(3) ? 0 : 3000; break;
        case 10: g.vmot_flt = rnd(2); break;
        case 11: g.out_flt = rnd(4) == 0; break;
        case 12: g.enc_fitted = rnd(4) != 0; break;
        case 13: g.rotor_stalled = rnd(4) == 0; break;
        case 14: g.button = rnd(3) == 0; break;
        case 15: g.diag0_low = rnd(2); break;
        case 16: g.reg[tmc5240::reg::DRV_STATUS] = rnd(8) ? 0 : tmc5240::kDrvS2gb; break;
        default: r.cmd(kCommands[rnd(sizeof(kCommands) / sizeof(kCommands[0]))]); break;
      }
      const uint32_t ms = 1 + rnd(rnd(4) ? 60 : 800);
      r.run(ms);
      low_supply_ms = g.vbus_mV < 16000 ? low_supply_ms + ms : 0;

      // Standing invariants.
      expectNoViolations();
      if (!g.vmot_en) TEST_ASSERT_FALSE_MESSAGE(g.sleepn, "SLEEPN high with the rail off");
      if (!g.sleepn) TEST_ASSERT_FALSE_MESSAGE(g.bridge, "bridge on with the driver asleep");
      if (low_supply_ms > 30) {
        TEST_ASSERT_FALSE_MESSAGE(g.vmot_en, "motor rail on without a 20 V supply");
        TEST_ASSERT_FALSE_MESSAGE(g.out_en, "OUT on without a 20 V supply");
      }
      if (g.vmot() >= 23000) {
        r.run(2);
        TEST_ASSERT_FALSE_MESSAGE(g.bridge, "bridge still on with VMOT at 23 V");
      }
      TEST_ASSERT_FALSE(g.restarted);
    }

    // Whatever happened, a clean board comes back with clear + enable.
    g.vbus_mV = 20000; g.pd_contract = true; g.pd_mA = 3000;
    g.cc1_mV = g.cc2_mV = 3300;
    g.vmot_lift_mV = g.vmot_sag_mV = 0;
    g.vmot_flt = g.out_flt = g.button = g.diag0_low = g.rotor_stalled = false;
    g.enc_fitted = true;
    g.reg[tmc5240::reg::DRV_STATUS] = 0;
    r.run(700);
    r.cmd("disable");
    r.run(6000);
    TEST_ASSERT_FALSE(g.vmot_en);
    r.cmd("clear");
    r.cmd("set budget 0");
    r.cmd("set current 1200");
    r.cmd("out off");
    r.run(100);
    r.enable();
    r.cmd("zero");
    r.cmd("move 360");
    r.run(8000);
    TEST_ASSERT_EQUAL(51200, sim::xActual());
    TEST_ASSERT_TRUE(r.statusHas("\"fault\":\"none\""));
    TEST_ASSERT_FALSE(r.statusHas("lost_steps"));
    expectNoViolations();
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_5v_supply_keeps_everything_off);
  RUN_TEST(test_enable_sequence);
  RUN_TEST(test_ov_polarity_is_learned_either_way);
  RUN_TEST(test_position_move_velocity_and_stop);
  RUN_TEST(test_disable_while_moving_ramps_down_first);
  RUN_TEST(test_every_enable_configures_the_driver_again);
  RUN_TEST(test_braking_guard_hold_resume_and_fault);
  RUN_TEST(test_braking_guard_timeout);
  RUN_TEST(test_efuse_fault_line);
  RUN_TEST(test_supply_loss_and_dead_rail);
  RUN_TEST(test_driver_missing_reset_and_errors);
  RUN_TEST(test_out_port);
  RUN_TEST(test_out_port_respects_the_budget);
  RUN_TEST(test_motor_current_follows_the_budget);
  RUN_TEST(test_shrinking_budget_derates_the_motor_before_cutting_downstream);
  RUN_TEST(test_no_motion_commands_while_disabling);
  RUN_TEST(test_clear_during_a_braking_hold_does_not_strand_the_motor);
  RUN_TEST(test_current_raised_just_before_a_move_is_completed_afterwards);
  RUN_TEST(test_position_is_kept_when_the_driver_dies);
  RUN_TEST(test_enable_does_not_wait_for_the_supply_to_come_back);
  RUN_TEST(test_reboot_while_moving_stops_the_motor_first);
  RUN_TEST(test_budget_too_small_disables_once_and_cleanly);
  RUN_TEST(test_ov_unverified_survives_clear);
  RUN_TEST(test_lost_steps_are_detected);
  RUN_TEST(test_wrong_encoder_direction_is_caught_and_fixable);
  RUN_TEST(test_without_an_encoder_the_motor_still_runs);
  RUN_TEST(test_encoder_dropout_and_return);
  RUN_TEST(test_button);
  RUN_TEST(test_settings_zero_and_reboot);
  RUN_TEST(test_millisecond_counter_wrap);
  RUN_TEST(test_status_fits_its_buffer);
  RUN_TEST(test_random_commands_and_faults_never_break_the_rules);
  return UNITY_END();
}
