#include "out_port.h"

namespace outport {

const char* stateName(State s) {
  switch (s) {
    case State::Disarmed:  return "disarmed";
    case State::Detecting: return "detecting";
    case State::On:        return "on";
    case State::Fault:     return "fault";
  }
  return "?";
}

const char* reasonName(Reason r) {
  switch (r) {
    case Reason::Disarmed:   return "disarmed";
    case Reason::NoSink:     return "no_sink";
    case Reason::NoSupply:   return "no_20v";
    case Reason::Budget:     return "budget";
    case Reason::Debounce:   return "debounce";
    case Reason::On:         return "on";
    case Reason::EfuseFault: return "efuse_fault";
  }
  return "?";
}

bool Fsm::step(const Inputs& in) {
  const bool attached = sense::sinkAttached(in.cc1, in.cc2);

  if (!in.armed) {  // disarming also clears a latched fault
    state_ = State::Disarmed;
    reason_ = Reason::Disarmed;
    timing_ = false;
    return false;
  }

  switch (state_) {
    case State::Disarmed:
      state_ = State::Detecting;
      timing_ = false;
      [[fallthrough]];

    case State::Detecting:
      if (!in.supply_ok)      { reason_ = Reason::NoSupply; timing_ = false; }
      else if (!attached)     { reason_ = Reason::NoSink;   timing_ = false; }
      else if (!in.budget_ok) { reason_ = Reason::Budget;   timing_ = false; }
      else if (!timing_)      { reason_ = Reason::Debounce; timing_ = true; t_mark_ms_ = in.now_ms; }
      else if (in.now_ms - t_mark_ms_ >= cfg_.attach_debounce_ms) {
        state_ = State::On;
        reason_ = Reason::On;
        timing_ = false;
        flt_timing_ = false;
        t_on_ms_ = in.now_ms;
      }
      break;

    case State::On: {
      const bool flt = in.efuse_fault && in.now_ms - t_on_ms_ >= cfg_.flt_blank_ms;
      if (!flt) {
        flt_timing_ = false;
      } else if (!flt_timing_) {
        flt_timing_ = true;
        t_flt_ms_ = in.now_ms;
      }
      if (flt_timing_ && in.now_ms - t_flt_ms_ >= cfg_.flt_debounce_ms) {
        state_ = State::Fault;
        reason_ = Reason::EfuseFault;
      } else if (!in.supply_ok) {
        state_ = State::Detecting; reason_ = Reason::NoSupply; timing_ = false;
      } else if (!in.budget_ok) {
        state_ = State::Detecting; reason_ = Reason::Budget; timing_ = false;
      } else if (!attached) {
        if (!timing_) { timing_ = true; t_mark_ms_ = in.now_ms; }
        else if (in.now_ms - t_mark_ms_ >= cfg_.detach_debounce_ms) {
          state_ = State::Detecting; reason_ = Reason::NoSink; timing_ = false;
        }
      } else {
        timing_ = false;
      }
      break;
    }

    case State::Fault:  // stays off until the user disarms and arms again
      break;
  }
  return state_ == State::On;
}

}  // namespace outport
