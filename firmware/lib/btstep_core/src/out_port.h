// Chain OUT port: 20 V pass-through to the next BT-Step unit through eFuse U7.
//
// OUT is enabled only when all of these hold:
//   - the user armed it ("out on"); it is never armed at boot,
//   - exactly one OUT CC line shows a sink pull-down (Rd) for the debounce time,
//   - the supply is in the 20 V window and the budget has room for a downstream unit.
// It is switched off when the sink is removed, on an eFuse fault (latched), when the
// supply or budget goes away, or when the user disarms it.
//
// Limit that firmware cannot remove (design review 4): any USB-C sink presents the same
// Rd, so an armed OUT port gives 20 V to whatever is plugged in.
#pragma once

#include <cstdint>

#include "sense.h"

namespace outport {

enum class State : uint8_t { Disarmed, Detecting, On, Fault };

enum class Reason : uint8_t {  // why the port is in its present state, for the status report
  Disarmed, NoSink, NoSupply, Budget, Debounce, On, EfuseFault,
};

const char* stateName(State s);
const char* reasonName(Reason r);

struct Config {
  uint32_t attach_debounce_ms = 150;  // tCCDebounce is 100 to 200 ms
  uint32_t detach_debounce_ms = 30;   // a few ADC samples; tSRCDisconnect is at most 20 ms
  // OUT_FLTn is also low while the eFuse blocks reverse current (TPS25947 datasheet
  // table 7-3), for example during a dip of VBUS_IN. Those episodes are short because
  // the downstream unit keeps drawing current; a real fault holds the line low.
  uint32_t flt_blank_ms       = 5;    // ignore right after OUT_EN
  uint32_t flt_debounce_ms    = 20;   // low for this long: fault
};

struct Inputs {
  uint32_t now_ms = 0;
  sense::CcState cc1 = sense::CcState::Open;
  sense::CcState cc2 = sense::CcState::Open;
  bool armed       = false;  // user request
  bool supply_ok   = false;  // VBUS in the 20 V window
  bool budget_ok   = false;  // power::Allocation::out_allowed
  bool efuse_fault = false;  // OUT_FLTn is low
};

class Fsm {
 public:
  explicit Fsm(const Config& cfg = Config()) : cfg_(cfg) {}

  // Returns the level for OUT_EN.
  bool step(const Inputs& in);

  State state() const { return state_; }
  Reason reason() const { return reason_; }
  bool on() const { return state_ == State::On; }

 private:
  Config cfg_;
  State state_ = State::Disarmed;
  Reason reason_ = Reason::Disarmed;
  uint32_t t_mark_ms_ = 0;   // start of the running debounce
  bool timing_ = false;
  uint32_t t_on_ms_ = 0;
  uint32_t t_flt_ms_ = 0;
  bool flt_timing_ = false;
};

}  // namespace outport
