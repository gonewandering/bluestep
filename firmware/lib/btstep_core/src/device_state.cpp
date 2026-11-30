#include "device_state.h"

namespace btstep {

const char* faultName(FaultCode f) {
  switch (f) {
    case FaultCode::None:         return "none";
    case FaultCode::VmotEfuse:    return "vmot_efuse";
    case FaultCode::RailTimeout:  return "rail_timeout";
    case FaultCode::RailLost:     return "rail_lost";
    case FaultCode::VbusLost:     return "vbus_lost";
    case FaultCode::VbusOver:     return "vbus_over";
    case FaultCode::DriverComm:   return "driver_comm";
    case FaultCode::DriverReset:  return "driver_reset";
    case FaultCode::DriverError:  return "driver_error";
    case FaultCode::OverTemp:     return "overtemp";
    case FaultCode::Overvoltage:  return "overvoltage";
    case FaultCode::RegenTimeout: return "regen_timeout";
  }
  return "?";
}

}  // namespace btstep
