// Motor rail sequencing: VMOT eFuse enable, TMC5240 SLEEPN, driver initialisation.
//
// Rules from docs/design-review.md, "What firmware must do":
//   1. VMOT_EN stays low until the supply is at about 20 V.
//   2. SLEEPN stays low until VMOT is up; the driver needs 2.5 ms after SLEEPN rises.
//   3. The TMC5240 loses its registers whenever VMOT is off, so every pass through
//      Rising ends in a fresh driver initialisation.
//
// The machine is pure: the controller feeds it measurements and applies its outputs.
#pragma once

#include <cstdint>

#include "device_state.h"

namespace rail {

enum class State : uint8_t {
  Off,     // VMOT_EN low, SLEEPN low
  Rising,  // VMOT_EN high, waiting for VMOT to reach VBUS
  Waking,  // SLEEPN high, waiting for the driver to wake
  Init,    // controller is configuring the TMC5240
  Ready,   // driver configured; the bridge may be enabled
  Fault,   // latched; everything off until clearFault()
};

const char* stateName(State s);

struct Config {
  int32_t  vbus_on_mV     = 18000;  // VMOT is enabled only at or above this
  int32_t  vbus_lost_mV   = 16000;  // below this while on: supply lost
  int32_t  vbus_over_mV   = 22500;  // above this: refuse / switch off (eFuse OVLO is 23.6 V)
  int32_t  vmot_drop_mV   = 1500;   // VMOT must come within this of VBUS
  int32_t  vmot_lost_mV   = 15000;  // below this while Ready: rail collapsed
  uint32_t rise_min_ms    = 10;     // settle time after VMOT_EN (soft start is about 3.3 ms)
  uint32_t rise_timeout_ms = 100;
  // VMOT_FLTn. The TPS259470 also pulls it low while it blocks reverse current
  // (datasheet table 7-3), which is whenever the braking motor lifts VMOT above VBUS,
  // and it stays low until VMOT is 0.1 V under VBUS again. So a low line counts as a
  // fault only while VMOT is clearly below VBUS, and only if it lasts.
  uint32_t flt_blank_ms    = 5;     // ignore right after VMOT_EN
  uint32_t flt_debounce_ms = 20;
  int32_t  flt_margin_mV   = 1000;  // VMOT this far under VBUS: not reverse blocking
  uint32_t wake_ms        = 5;      // SLEEPN high to first SPI access (datasheet: 2.5 ms)
  uint32_t init_timeout_ms = 500;
};

struct Inputs {
  uint32_t now_ms     = 0;
  int32_t  vbus_mV    = 0;
  int32_t  vmot_mV    = 0;
  bool     efuse_fault = false;  // VMOT_FLTn is low (raw; the machine qualifies it)
  bool     want_on    = false;   // the user asked for the motor rail
};

struct Outputs {
  bool vmot_en     = false;
  bool sleepn      = false;
  bool start_init  = false;  // true for exactly one step: run the driver initialisation now
  bool driver_ready = false; // TMC5240 is configured and may be used
};

class Fsm {
 public:
  explicit Fsm(const Config& cfg = Config()) : cfg_(cfg) {}

  Outputs step(const Inputs& in);

  // Result of the initialisation requested by start_init.
  void driverInitResult(bool ok);
  // Latch a fault found outside this machine (driver error, braking overvoltage...).
  void trip(btstep::FaultCode f);
  // Leave Fault for Off. The motor rail stays off until want_on is given again.
  void clearFault();

  State state() const { return state_; }
  btstep::FaultCode fault() const { return fault_; }
  // True while Off because the supply is not in the 20 V window.
  bool supplyOk(int32_t vbus_mV) const {
    return vbus_mV >= cfg_.vbus_on_mV && vbus_mV <= cfg_.vbus_over_mV;
  }
  const Config& config() const { return cfg_; }

 private:
  Outputs outputs(bool start_init = false) const;
  void enter(State s, uint32_t now_ms) { state_ = s; t_enter_ms_ = now_ms; }

  Config cfg_;
  State state_ = State::Off;
  btstep::FaultCode fault_ = btstep::FaultCode::None;
  uint32_t t_enter_ms_ = 0;
  uint32_t t_en_ms_ = 0;       // when VMOT_EN went high
  uint32_t t_flt_ms_ = 0;      // since when VMOT_FLTn has looked like a real fault
  bool flt_timing_ = false;
  bool init_result_pending_ = false;
  bool init_ok_ = false;
};

}  // namespace rail
