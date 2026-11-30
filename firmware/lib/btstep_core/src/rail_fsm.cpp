#include "rail_fsm.h"

namespace rail {

using btstep::FaultCode;

const char* stateName(State s) {
  switch (s) {
    case State::Off:    return "off";
    case State::Rising: return "rising";
    case State::Waking: return "waking";
    case State::Init:   return "init";
    case State::Ready:  return "ready";
    case State::Fault:  return "fault";
  }
  return "?";
}

Outputs Fsm::outputs(bool start_init) const {
  Outputs o;
  o.vmot_en = state_ == State::Rising || state_ == State::Waking || state_ == State::Init ||
              state_ == State::Ready;
  o.sleepn = state_ == State::Waking || state_ == State::Init || state_ == State::Ready;
  o.driver_ready = state_ == State::Ready;
  o.start_init = start_init;
  return o;
}

void Fsm::trip(FaultCode f) {
  if (f == FaultCode::None || state_ == State::Fault) return;  // keep the first cause
  fault_ = f;
  state_ = State::Fault;
}

void Fsm::clearFault() {
  if (state_ != State::Fault) return;
  fault_ = FaultCode::None;
  state_ = State::Off;
}

void Fsm::driverInitResult(bool ok) {
  if (state_ != State::Init) return;
  init_result_pending_ = true;
  init_ok_ = ok;
}

Outputs Fsm::step(const Inputs& in) {
  const uint32_t in_state_ms = in.now_ms - t_enter_ms_;
  bool start_init = false;

  // Checks that apply whenever VMOT_EN is high.
  if (state_ == State::Rising || state_ == State::Waking || state_ == State::Init ||
      state_ == State::Ready) {
    if (!in.want_on) {
      state_ = State::Off;
      return outputs();
    }
    // FLTn low with VMOT at or above VBUS is reverse-current blocking, not a fault.
    const bool flt = in.efuse_fault && in.now_ms - t_en_ms_ >= cfg_.flt_blank_ms &&
                     in.vmot_mV < in.vbus_mV - cfg_.flt_margin_mV;
    if (!flt) {
      flt_timing_ = false;
    } else if (!flt_timing_) {
      flt_timing_ = true;
      t_flt_ms_ = in.now_ms;
    }
    if (flt_timing_ && in.now_ms - t_flt_ms_ >= cfg_.flt_debounce_ms) {
      trip(FaultCode::VmotEfuse);
    } else if (in.vbus_mV > cfg_.vbus_over_mV) {
      trip(FaultCode::VbusOver);
    } else if (in.vbus_mV < cfg_.vbus_lost_mV) {
      trip(FaultCode::VbusLost);
    }
    if (state_ == State::Fault) return outputs();
  }

  switch (state_) {
    case State::Off:
      if (in.want_on && supplyOk(in.vbus_mV)) {
        t_en_ms_ = in.now_ms;
        flt_timing_ = false;
        enter(State::Rising, in.now_ms);
      }
      break;

    case State::Rising:
      if (in_state_ms >= cfg_.rise_min_ms && in.vmot_mV >= in.vbus_mV - cfg_.vmot_drop_mV) {
        enter(State::Waking, in.now_ms);
      } else if (in_state_ms >= cfg_.rise_timeout_ms) {
        trip(FaultCode::RailTimeout);
      }
      break;

    case State::Waking:
      if (in_state_ms >= cfg_.wake_ms) {
        init_result_pending_ = false;
        enter(State::Init, in.now_ms);
        start_init = true;
      }
      break;

    case State::Init:
      if (init_result_pending_) {
        init_result_pending_ = false;
        if (init_ok_) enter(State::Ready, in.now_ms); else trip(FaultCode::DriverComm);
      } else if (in_state_ms >= cfg_.init_timeout_ms) {
        trip(FaultCode::DriverComm);
      }
      break;

    case State::Ready:
      // A collapsed rail with FLTn low is the eFuse having shut down; without it the
      // cause is unknown.
      if (in.vmot_mV < cfg_.vmot_lost_mV)
        trip(in.efuse_fault ? FaultCode::VmotEfuse : FaultCode::RailLost);
      break;

    case State::Fault:
      break;
  }
  return outputs(start_init);
}

}  // namespace rail
