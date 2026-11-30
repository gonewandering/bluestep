#include "power_budget.h"

#include <algorithm>

namespace power {

int32_t sourceBudget_mA(bool pd_contract, int32_t pd_mA, int32_t override_mA,
                        const BudgetConfig& cfg) {
  int32_t budget;
  if (pd_contract && pd_mA > 0) {
    budget = pd_mA;
    if (override_mA > 0) budget = std::min(budget, override_mA);
  } else if (override_mA > 0) {
    budget = override_mA;
  } else {
    budget = cfg.no_pd_default_mA;
  }
  return std::min(budget, cfg.cable_limit_mA);
}

int32_t unitInput_mW(int32_t motor_rms_mA, const BudgetConfig& cfg) {
  if (motor_rms_mA <= 0) return cfg.logic_mW;
  const int64_t i = motor_rms_mA;
  // Two phases, each carrying the RMS current.
  const int64_t copper_mW = 2 * i * i * cfg.motor_r_mOhm / 1000000;
  // Driver loss and available shaft power both scale roughly with current.
  const int64_t scaled_mW = static_cast<int64_t>(cfg.driver_mW + cfg.mech_mW) * i / cfg.ref_run_mA;
  return static_cast<int32_t>(cfg.logic_mW + copper_mW + scaled_mW);
}

int32_t unitInput_mA(int32_t motor_rms_mA, int32_t vbus_mV, const BudgetConfig& cfg) {
  if (vbus_mV <= 0) return INT32_MAX;
  const int64_t mW = unitInput_mW(motor_rms_mA, cfg);
  return static_cast<int32_t>((mW * 1000 + vbus_mV - 1) / vbus_mV);  // round up
}

int32_t maxMotorCurrent_mA(int32_t avail_mA, int32_t vbus_mV, int32_t request_mA,
                           const BudgetConfig& cfg) {
  if (request_mA < cfg.min_motor_mA) return 0;
  if (unitInput_mA(cfg.min_motor_mA, vbus_mV, cfg) > avail_mA) return 0;
  int32_t lo = cfg.min_motor_mA;  // fits
  int32_t hi = request_mA;
  if (unitInput_mA(hi, vbus_mV, cfg) <= avail_mA) return hi;
  while (hi - lo > 1) {  // invariant: lo fits, hi does not
    const int32_t mid = lo + (hi - lo) / 2;
    if (unitInput_mA(mid, vbus_mV, cfg) <= avail_mA) lo = mid; else hi = mid;
  }
  return lo;
}

Allocation allocate(const BudgetInputs& in, const BudgetConfig& cfg) {
  Allocation a;
  a.out_reserve_mA = cfg.downstream_unit_mA * std::max<int32_t>(in.chain_units, 1);
  const int32_t logic_only_mA = unitInput_mA(0, in.vbus_mV, cfg);

  if (in.out_on) {
    a.out_allowed = in.budget_mA - logic_only_mA >= a.out_reserve_mA;
    const int32_t avail = a.out_allowed ? in.budget_mA - a.out_reserve_mA : in.budget_mA;
    a.motor_limit_mA = maxMotorCurrent_mA(avail, in.vbus_mV, in.motor_request_mA, cfg);
  } else {
    a.motor_limit_mA = maxMotorCurrent_mA(in.budget_mA, in.vbus_mV, in.motor_request_mA, cfg);
    const bool motor_full = a.motor_limit_mA >= in.motor_request_mA;
    a.out_allowed = motor_full &&
        in.budget_mA - unitInput_mA(in.motor_request_mA, in.vbus_mV, cfg) >= a.out_reserve_mA;
  }
  a.motor_derated = a.motor_limit_mA < in.motor_request_mA;
  a.own_mA = unitInput_mA(a.motor_limit_mA, in.vbus_mV, cfg);
  a.headroom_mA = in.budget_mA - a.own_mA - ((in.out_on && a.out_allowed) ? a.out_reserve_mA : 0);
  return a;
}

}  // namespace power
