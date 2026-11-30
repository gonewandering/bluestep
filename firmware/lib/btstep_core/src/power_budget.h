// Supply budget: how much of the source's current this unit may use for its motor,
// and whether the chain OUT port may be switched on.
//
// Nothing on the board measures current, so this is worst-case accounting from the
// numbers in docs/spec.md section 5, not regulation. The source's own over-current
// protection and the two eFuses remain the hard limits.
#pragma once

#include <cstdint>

#include "board.h"

namespace power {

struct BudgetConfig {
  int32_t logic_mW           = 1900;  // ESP32 + radio peak, at the input
  int32_t driver_mW          = 1000;  // TMC5240 losses at the default run current
  int32_t mech_mW            = 5000;  // worst-case shaft power at the default run current
  int32_t ref_run_mA         = board::kMotorRun_mA;  // current the two numbers above refer to
  int32_t motor_r_mOhm       = board::kMotorR_mOhm_hot;
  int32_t downstream_unit_mA = 650;   // one chained unit, worst case at 20 V
  int32_t no_pd_default_mA   = 1000;  // assumed when 20 V is present without a PD contract
  int32_t cable_limit_mA     = 3000;  // any USB-C cable; also the OUT eFuse limit
  int32_t min_motor_mA       = 200;   // below this the motor is not worth enabling
};

// Current the source is taken to provide.
//   pd_contract / pd_mA: from the CH224Q (register 0x50, valid only with a PD contract)
//   override_mA: set by the app ("set budget"); 0 = none. A chained unit has no PD
//   contract of its own, so the app must tell it what the head unit can spare.
int32_t sourceBudget_mA(bool pd_contract, int32_t pd_mA, int32_t override_mA,
                        const BudgetConfig& cfg = BudgetConfig());

// Worst-case input power / current of this unit with the motor at the given RMS current
// (0 = motor rail off).
int32_t unitInput_mW(int32_t motor_rms_mA, const BudgetConfig& cfg = BudgetConfig());
int32_t unitInput_mA(int32_t motor_rms_mA, int32_t vbus_mV,
                     const BudgetConfig& cfg = BudgetConfig());

// Largest motor RMS current, not above request_mA, whose worst-case input fits in
// avail_mA. 0 when even min_motor_mA does not fit.
int32_t maxMotorCurrent_mA(int32_t avail_mA, int32_t vbus_mV, int32_t request_mA,
                           const BudgetConfig& cfg = BudgetConfig());

struct BudgetInputs {
  int32_t budget_mA        = 0;     // from sourceBudget_mA()
  int32_t vbus_mV          = 20000;
  int32_t motor_request_mA = board::kMotorRun_mA;  // configured run current
  bool    out_on           = false; // OUT port currently enabled
  int32_t chain_units      = 1;     // units to reserve for downstream of the OUT port
};

struct Allocation {
  int32_t motor_limit_mA = 0;     // run current the motor may use (0 = may not run)
  bool    motor_derated  = false; // limit is below the request
  bool    out_allowed    = false; // OUT may be (or stay) on
  int32_t out_reserve_mA = 0;     // current set aside for downstream units
  int32_t own_mA         = 0;     // this unit's worst-case input at motor_limit_mA
  int32_t headroom_mA    = 0;     // budget - own - reserve (reserve counted only if OUT is on)
};

// Policy:
//  - OUT off: the motor may use the whole budget. OUT may be switched on only if the
//    reserve fits next to the motor at its full requested current, so enabling OUT
//    never forces the motor down.
//  - OUT on: the downstream reserve is protected. If the budget shrinks or the
//    requested current is raised, the motor is derated instead of cutting power to
//    units further down the chain. OUT goes off only when logic + reserve no longer fit.
Allocation allocate(const BudgetInputs& in, const BudgetConfig& cfg = BudgetConfig());

}  // namespace power
