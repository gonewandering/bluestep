#include "controller.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "board.h"
#include "command.h"
#include "config_store.h"
#include "device_state.h"
#include "drivers.h"
#include "hal.h"
#include "lost_step.h"
#include "motion.h"
#include "mt6701.h"
#include "out_port.h"
#include "power_budget.h"
#include "rail_fsm.h"
#include "regen.h"
#include "sense.h"
#include "status_led.h"
#include "tmc5240.h"
#include "units.h"
#include "version.h"
#include "wifi.h"

namespace controller {

namespace {

using btstep::FaultCode;
namespace warn = btstep::warn;

const char* TAG = "ctl";

// Log lines from the control task go through a queue to a low-priority task. Writing to
// the USB console busy-waits for the host (about a millisecond per line, up to 50 ms if
// the host stops reading), which the 1 kHz loop cannot afford while it guards VMOT.
struct LogLine {
  char level;
  char text[127];
};
QueueHandle_t s_log = nullptr;

void clog(char level, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void clog(char level, const char* fmt, ...) {
  if (!s_log) return;
  LogLine line;
  line.level = level;
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line.text, sizeof(line.text), fmt, ap);
  va_end(ap);
  xQueueSend(s_log, &line, 0);  // dropped if the queue is full
}
#define LOGE(...) clog('E', __VA_ARGS__)
#define LOGW(...) clog('W', __VA_ARGS__)
#define LOGI(...) clog('I', __VA_ARGS__)

void logTask(void*) {
  LogLine line;
  for (;;) {
    if (xQueueReceive(s_log, &line, portMAX_DELAY) != pdTRUE) continue;
    if (line.level == 'E') ESP_LOGE(TAG, "%s", line.text);
    else if (line.level == 'W') ESP_LOGW(TAG, "%s", line.text);
    else ESP_LOGI(TAG, "%s", line.text);
  }
}

constexpr uint32_t kSlowPeriod_ms = 10;     // state machines, driver poll, UI
constexpr uint32_t kPdPeriod_ms = 500;      // CH224Q poll
constexpr uint32_t kEncTimeout_ms = 50;     // no valid frame for this long: encoder lost
constexpr uint32_t kSettle_ms = 300;        // rotor pull-in after the bridge is enabled
constexpr uint32_t kDisableTimeout_ms = 15000;
constexpr uint32_t kLongPress_ms = 3000;

struct Request {
  const char* line;
  char* reply;
  size_t size;
  SemaphoreHandle_t done;
};

QueueHandle_t s_queue = nullptr;
TaskHandle_t s_task = nullptr;

// Appends formatted text to a fixed buffer without ever overrunning it.
class Writer {
 public:
  Writer(char* buf, size_t size) : buf_(buf), size_(size) {
    if (size_) buf_[0] = '\0';
  }
  void add(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
    if (len_ + 1 >= size_) return;
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(buf_ + len_, size_ - len_, fmt, ap);
    va_end(ap);
    if (n > 0) len_ = std::min(len_ + static_cast<size_t>(n), size_ - 1);
  }

 private:
  char* buf_;
  size_t size_;
  size_t len_ = 0;
};

int32_t nearestPdLevel_mV(int32_t vbus_mV) {
  static const int32_t levels[] = {5000, 9000, 12000, 15000, 20000};
  int32_t best = levels[0];
  for (int32_t l : levels)
    if (std::abs(vbus_mV - l) < std::abs(vbus_mV - best)) best = l;
  return best;
}

class Controller {
 public:
  explicit Controller(const settings::Settings& s) : set_(s) { map_.setDirection(set_.enc_dir); }

  void run() {
    esp_task_wdt_add(nullptr);
    uint32_t t_slow = hal::millis();
    for (;;) {
      // One pass per tick (1 ms), or sooner when a fault line changes.
      ulTaskNotifyTake(pdTRUE, 1);
      const uint32_t now = hal::millis();
      fast(now);
      if (now - t_slow >= kSlowPeriod_ms) {
        t_slow = now;
        slow(now);
      }
      Request* r = nullptr;
      while (xQueueReceive(s_queue, &r, 0) == pdTRUE) {
        handle(r->line, r->reply, r->size, now);
        xSemaphoreGive(r->done);
      }
      esp_task_wdt_reset();
    }
  }

  // The three entry points below are public so the host-side simulation test
  // (test/test_sim) can drive this class without the task around it.

  // ------------------------------------------------------------ 1 kHz part
  void fast(uint32_t now) {
    readEncoder(now);
    if (rail_.state() != rail::State::Ready) return;

    // Braking guard: VMOT from the ADC and the driver's overvoltage output.
    // The lower of two conversions: one noisy sample (the radio is transmitting next to
    // the ADC) must not be able to latch a fault.
    const int32_t a = hal::adcPin_mV(board::kAdcChVmot);
    const int32_t b = hal::adcPin_mV(board::kAdcChVmot);
    vmot_mV_ = sense::dividerInput_mV(std::min(a, b));
    const bool ov = ov_verified_ && hal::ovLevel() != ov_idle_;
    switch (guard_.update(now, vmot_mV_, vbus_mV_, ov, moving_)) {
      case regen::Guard::Action::None:
        // The guard and the driver must agree about a hold; if they ever do not, the
        // ramp generator would keep its velocity for ever.
        if (drv_.held() && !guard_.holding()) drv_.resume(guard_.decelScale_q8());
        break;
      case regen::Guard::Action::Hold:
        drv_.hold();
        warn_ |= warn::kRegenLimited;
        LOGW("VMOT %ld mV while braking: deceleration suspended", static_cast<long>(vmot_mV_));
        break;
      case regen::Guard::Action::Resume:
        drv_.resume(guard_.decelScale_q8());
        LOGW("VMOT recovered: deceleration now %u/256 of the setting", guard_.decelScale_q8());
        break;
      case regen::Guard::Action::Fault: {
        hal::setBridge(false);  // first; then find out what to call it
        bridge_on_ = false;
        FaultCode f = FaultCode::Overvoltage;
        if (ov && vmot_mV_ < guard_.softThreshold_mV(vbus_mV_)) {
          // TMC_OV says overvoltage, the ADC says VMOT is normal. The OV line also
          // leaves its idle level when the driver is dead or has reset: ask it.
          const motion::Sample check = drv_.sample();
          if (check.spi_status == 0xFF && check.ramp_stat == 0xFFFFFFFF) f = FaultCode::DriverComm;
          else if (check.spi_status & tmc5240::kSpiResetFlag) f = FaultCode::DriverReset;
        }
        LOGE("VMOT guard: %ld mV, TMC_OV %s", static_cast<long>(vmot_mV_), ov ? "active" : "inactive");
        trip(f);
        break;
      }
      case regen::Guard::Action::Timeout:
        trip(FaultCode::RegenTimeout);
        break;
    }
  }

 private:
  void readEncoder(uint32_t now) {
    mt6701::Frame f;
    enc_fresh_ = aligner_.decode(enc::readRaw(), f) && !f.lossOfTrack();
    if (enc_fresh_) {
      enc_frame_ = f;
      enc_ok_ms_ = now;
      enc_counts_ = turns_.update(f.angle);
      if (!enc_ok_) {
        // First frame, or back after a drop-out: whole turns may have been missed, so
        // the encoder has to be tied to the commanded position again. With the driver
        // running that is done at standstill against a fresh XACTUAL (serviceDriver);
        // a position read up to 10 ms ago would be off by the distance travelled since.
        enc_ok_ = true;
        lost_.reset();
        if (rail_.state() == rail::State::Ready) enc_retie_ = true;
        else map_.sync(enc_counts_, x_saved_);
      }
    } else if (enc_ok_ && now - enc_ok_ms_ > kEncTimeout_ms) {
      enc_ok_ = false;
      turns_.reset();
    }
  }

 public:
  // ----------------------------------------------------------- 100 Hz part
  void slow(uint32_t now) {
    vbus_mV_ = sense::dividerInput_mV(hal::adcPin_mV(board::kAdcChVbus, 4));
    if (rail_.state() != rail::State::Ready)
      vmot_mV_ = sense::dividerInput_mV(hal::adcPin_mV(board::kAdcChVmot, 4));
    cc1_mV_ = hal::adcPin_mV(board::kAdcChOutCc1, 2);
    cc2_mV_ = hal::adcPin_mV(board::kAdcChOutCc2, 2);
    // The I2C read takes about a millisecond, and tens of them on a stuck bus, during
    // which VMOT is not watched: not while the motor moves. The supply voltage, which is
    // what matters then, comes from the ADC.
    const uint32_t pd_period = pd_.present ? kPdPeriod_ms : 10 * kPdPeriod_ms;
    if (!moving_ && (!pd_polled_ || now - t_pd_ >= pd_period)) {
      pd_polled_ = true;
      t_pd_ = now;
      pd::poll(pd_);
    }
    const bool supply_ok = rail_.supplyOk(vbus_mV_);

    // Supply budget (design review rule 6).
    budget_mA_ = power::sourceBudget_mA(pd_.contract, pd_.source_mA, set_.budget_mA);
    power::BudgetInputs bi;
    bi.budget_mA = budget_mA_;
    bi.vbus_mV = std::max<int32_t>(18000, vbus_mV_ / 100 * 100);  // steady input for the search
    bi.motor_request_mA = set_.run_mA;
    bi.out_on = out_.on();
    bi.chain_units = set_.chain_units;
    alloc_ = power::allocate(bi);
    setWarn(warn::kNoPdInfo, supply_ok && !pd_.contract && set_.budget_mA == 0);
    setWarn(warn::kEncoderInvalid, !enc_ok_);
    setWarn(warn::kMagnetField, enc_ok_ && enc_frame_.field() != mt6701::Field::Normal);

    setWarn(warn::kOvUnverified, rail_.state() == rail::State::Ready && !ov_verified_);

    if (want_on_ && !disable_pending_ && supply_ok && alloc_.motor_limit_mA == 0) {
      LOGW("supply budget (%ld mA) no longer covers the motor: disabling",
           static_cast<long>(budget_mA_));
      requestDisable(now);
    }
    // An "enable" accepted just before the supply left the 20 V window must not wait
    // there and start the motor whenever the supply returns.
    if (want_on_ && !supply_ok && rail_.state() == rail::State::Off) want_on_ = false;

    stepRail(now);
    if (rail_.state() == rail::State::Ready && bridge_on_) serviceDriver(now);
    stepOut(now, supply_ok);
    button(now);
    updateLed(now, supply_ok);

    // Deferred work that writes flash or restarts: only with the motor rail off.
    const bool rail_off = rail_.state() == rail::State::Off || rail_.state() == rail::State::Fault;
    if (wifi_forget_pending_ && rail_off) {
      wifi_forget_pending_ = false;
      wifi::forget();
    }
    if (reboot_pending_ &&
        ((rail_off && now - reboot_t_ >= 200) || now - reboot_t_ >= kDisableTimeout_ms + 1000)) {
      allOff();
      esp_restart();
    }
  }

 private:
  void allOff() {
    hal::setBridge(false);
    hal::setSleepN(false);
    hal::setVmotEn(false);
    hal::setOutEn(false);
    bridge_on_ = false;
  }

  void stepRail(uint32_t now) {
    rail::Inputs in;
    in.now_ms = now;
    in.vbus_mV = vbus_mV_;
    in.vmot_mV = vmot_mV_;
    in.efuse_fault = hal::vmotFault();
    in.want_on = want_on_;

    const rail::State before = rail_.state();
    const rail::Outputs o = rail_.step(in);
    const rail::State after = rail_.state();

    // Off order: bridge, then SLEEPN, then the rail. On order is given by the states:
    // SLEEPN is only ever asked for while VMOT_EN is already high.
    if (!o.driver_ready && bridge_on_) {
      hal::setBridge(false);
      bridge_on_ = false;
    }
    if (!o.sleepn) hal::setSleepN(false);
    hal::setVmotEn(o.vmot_en);
    if (o.sleepn) hal::setSleepN(true);

    if (o.start_init) {
      // The TMC5240 has just woken with empty registers (design review rule 3).
      const int32_t x0 = encoderTied() ? map_.toUsteps(enc_counts_) : x_saved_;
      applied_mA_ = alloc_.motor_limit_mA > 0 ? alloc_.motor_limit_mA : set_.run_mA;
      current_incomplete_ = false;
      const motion::Driver::InitResult r = drv_.init(set_, applied_mA_, x0, vbus_mV_);
      ov_verified_ = r.ok && r.ov_verified;
      ov_idle_ = r.ov_idle_level;
      tmc_version_ = r.version;
      tmc_vs_mV_ = r.vsupply_mV;
      gstat_base_ = r.gstat;
      setWarn(warn::kOvUnverified, r.ok && !r.ov_verified);
      guard_.reset();
      lost_.reset();
      smp_ = motion::Sample();
      smp_.xactual = x0;
      have_sample_ = r.ok;
      rail_.driverInitResult(r.ok);
    }

    if (after == rail::State::Ready && before != rail::State::Ready) {
      hal::setBridge(true);
      bridge_on_ = true;
      // The rotor now pulls into the nearest full step: reload the position from the
      // encoder once it has. Moves are refused until then, so that they start from the
      // corrected position.
      resync_pending_ = encoderTied();
      resync_at_ = now + kSettle_ms;
      LOGI("motor enabled at %ld mA rms", static_cast<long>(drv_.runCurrent_mA()));
    }

    const bool was_up = before != rail::State::Off && before != rail::State::Fault;
    if (was_up && (after == rail::State::Off || after == rail::State::Fault)) {
      railDown();
      if (after == rail::State::Fault) {
        want_on_ = false;
        LOGE("FAULT %s (vbus %ld mV, vmot %ld mV)", btstep::faultName(rail_.fault()),
                 static_cast<long>(vbus_mV_), static_cast<long>(vmot_mV_));
      } else {
        LOGI("motor rail off");
      }
    }
  }

  // Bookkeeping when the driver loses power, for whatever reason.
  void railDown() {
    if (have_sample_) x_saved_ = smp_.xactual;
    have_sample_ = false;
    drv_.lost();
    moving_ = false;
    disable_pending_ = false;
    resync_pending_ = false;
    ov_verified_ = false;
    if (enc_retie_ && enc_ok_) map_.sync(enc_counts_, x_saved_);
    enc_retie_ = false;
  }

  // Latch a fault found outside the rail state machine and switch off at once.
  void trip(FaultCode f) {
    if (rail_.state() == rail::State::Fault) return;
    hal::setBridge(false);
    bridge_on_ = false;
    hal::setSleepN(false);
    hal::setVmotEn(false);
    rail_.trip(f);
    railDown();
    want_on_ = false;
    LOGE("FAULT %s (vbus %ld mV, vmot %ld mV, GSTAT 0x%lx, DRV_STATUS 0x%08lx)",
             btstep::faultName(f), static_cast<long>(vbus_mV_), static_cast<long>(vmot_mV_),
             static_cast<unsigned long>(fault_gstat_), static_cast<unsigned long>(drv_status_));
  }

  void serviceDriver(uint32_t now) {
    using namespace tmc5240;
    // Encoder and XACTUAL are read back to back so the two positions belong together.
    readEncoder(now);
    const motion::Sample fresh = drv_.sample();

    // Checked before it replaces the last good sample: that one holds the position
    // which is kept when the rail goes down.
    if (fresh.spi_status == 0xFF && fresh.ramp_stat == 0xFFFFFFFF) {  // SDO pulled up: no driver
      trip(FaultCode::DriverComm);
      return;
    }
    if (fresh.spi_status & kSpiResetFlag) {  // it lost its registers behind our back
      trip(FaultCode::DriverReset);
      return;
    }
    smp_ = fresh;
    have_sample_ = true;
    if ((smp_.spi_status & kSpiDriverError) || hal::diag0Low()) {
      if (checkDriverFlags()) return;
    }

    drv_.update(smp_);
    moving_ = smp_.vactual != 0 || drv_.mode() != motion::Driver::Mode::Idle;

    if (now - t_drvstat_ >= 100) {
      t_drvstat_ = now;
      drv_status_ = tmc::read(reg::DRV_STATUS);
      if (drv_status_ & kDrvOt) { trip(FaultCode::OverTemp); return; }
      if (drv_status_ & kDrvShortMask) { trip(FaultCode::DriverError); return; }
      setWarn(warn::kOverTempWarn, drv_status_ & kDrvOtpw);
    }
    if (now - t_temp_ >= 1000) {
      t_temp_ = now;
      temp_dC_ = tempAdcTo_dC(tmc::read(reg::ADC_TEMP));
      tmc_vs_mV_ = supplyAdcTo_mV(tmc::read(reg::ADC_VSUPPLY_AIN));
    }

    // Run current follows the budget (20 mA of hysteresis against ADC noise).
    const int32_t limit = alloc_.motor_limit_mA;
    if (limit > 0 && (std::abs(limit - applied_mA_) > 20 || (current_incomplete_ && !moving_))) {
      // While moving, the range is kept; a current above it is completed at standstill.
      current_incomplete_ = !drv_.setCurrent(limit, set_.hold_pct, !moving_);
      applied_mA_ = limit;
      LOGI("run current now %ld mA rms", static_cast<long>(drv_.runCurrent_mA()));
    }
    setWarn(warn::kCurrentDerated, alloc_.motor_derated);

    if (disable_pending_ && (!moving_ || now - disable_t_ >= kDisableTimeout_ms)) {
      disable_pending_ = false;
      want_on_ = false;
    }

    // The three uses of the encoder below need the reading taken a moment ago, not one
    // from before a drop-out: enc_ok_ stays true for 50 ms after the last good frame.
    if (enc_retie_ && enc_fresh_ && !moving_) {
      enc_retie_ = false;
      map_.sync(enc_counts_, smp_.xactual);
      lost_.reset();
    }

    if (resync_pending_ && static_cast<int32_t>(now - resync_at_) >= 0 && !moving_) {
      if (!encoderTied()) {
        resync_pending_ = false;      // no encoder: nothing to reload from
      } else if (enc_fresh_) {
        resync_pending_ = false;
        syncToEncoder();
      }
    }

    // Lost-step check: encoder against the commanded position.
    if (encoderTied() && enc_fresh_ && !resync_pending_) {
      const int32_t v = static_cast<int32_t>(regToVelocity(smp_.vactual));
      const bool was = lost_.tripped();
      if (lost_.update(smp_.xactual, map_.toUsteps(enc_counts_), v) && !was) {
        warn_ |= warn::kLostSteps;
        drv_.stop();
        LOGW("lost steps: encoder is %.1f deg from the commanded position; stopping",
                 units::ustepsToDeg(lost_.deviation()));
      }
    }
  }

  // DIAG0 or the driver_error status bit asked for attention. Returns true if it tripped.
  bool checkDriverFlags() {
    using namespace tmc5240;
    static const uint8_t addrs[] = {reg::GSTAT, reg::DRV_STATUS, reg::RAMP_STAT};
    uint32_t v[3] = {0, 0, 0};
    tmc::readMany(addrs, 3, v);
    fault_gstat_ = v[0];
    drv_status_ = v[1];
    // Only flags that appeared since the driver was configured count: a flag that could
    // not be cleared at start-up (seen and logged there) is not news.
    const uint32_t gstat = v[0] & ~gstat_base_;
    if (v[1] & kDrvOt) { trip(FaultCode::OverTemp); return true; }
    if ((gstat & (kGstatDrvErr | kGstatUvCp)) || (v[1] & kDrvShortMask)) {
      trip(FaultCode::DriverError);
      return true;
    }
    if (gstat & (kGstatReset | kGstatRegisterReset | kGstatVmUvlo)) {
      trip(FaultCode::DriverReset);
      return true;
    }
    // Not an error: DIAG0 also carries ramp events and the overtemperature pre-warning.
    if (v[2] & kRampEventsW1C) tmc::write(reg::RAMP_STAT, v[2] & kRampEventsW1C);
    return false;
  }

  void stepOut(uint32_t now, bool supply_ok) {
    outport::Inputs in;
    in.now_ms = now;
    in.cc1 = sense::classifyCc(cc1_mV_);
    in.cc2 = sense::classifyCc(cc2_mV_);
    in.armed = out_armed_ && !out_rearm_;  // one disarmed step releases a latched fault
    out_rearm_ = false;
    in.supply_ok = supply_ok;
    in.budget_ok = alloc_.out_allowed;
    in.efuse_fault = hal::outFault();
    const outport::State before = out_.state();
    hal::setOutEn(out_.step(in));
    if (out_.state() != before) {
      LOGI("OUT port %s (%s)", outport::stateName(out_.state()),
           outport::reasonName(out_.reason()));
    }
  }

  void button(uint32_t now) {
    const bool pressed = hal::buttonPressed();
    if (pressed && !btn_down_) {
      btn_down_ = true;
      btn_long_ = false;
      btn_t_ = now;
    } else if (pressed && !btn_long_ && now - btn_t_ >= kLongPress_ms) {
      btn_long_ = true;
      LOGW("BOOT held: forgetting the Wi-Fi network");
      requestDisable(now);
      wifi_forget_pending_ = true;  // done in slow() once the motor rail is off
    } else if (!pressed && btn_down_) {
      btn_down_ = false;
      if (!btn_long_ && now - btn_t_ >= 30) {
        if (rail_.state() == rail::State::Fault) clearFaults();
        else requestDisable(now);  // the local stop button
      }
    }
  }

  void updateLed(uint32_t now, bool supply_ok) {
    const rail::State rs = rail_.state();
    led::View v;
    v.fault = rs == rail::State::Fault;
    v.supply_20v = supply_ok;
    v.starting = rs == rail::State::Rising || rs == rail::State::Waking ||
                 rs == rail::State::Init || (rs == rail::State::Ready && resync_pending_);
    v.enabled = rs == rail::State::Ready;
    v.moving = moving_;
    v.warning = (warn_ & (warn::kLostSteps | warn::kRegenLimited | warn::kCurrentDerated |
                          warn::kOverTempWarn)) != 0 ||
                out_.state() == outport::State::Fault;
    hal::setLed(led::colorAt(led::patternFor(v), now));
  }

  // -------------------------------------------------------------- helpers
  void setWarn(uint16_t bit, bool on) {
    if (on) warn_ |= bit; else warn_ &= static_cast<uint16_t>(~bit);
  }

  void requestDisable(uint32_t now) {
    if (rail_.state() == rail::State::Ready && moving_) {
      drv_.stop();  // ramp down first: the braking limits apply to this stop too
      disable_pending_ = true;
      disable_t_ = now;
    } else {
      want_on_ = false;
      disable_pending_ = false;
    }
  }

  void clearFaults() {
    rail_.clearFault();
    warn_ = 0;
    lost_.reset();
    fault_gstat_ = 0;
    // The braking guard keeps what it has learned while the motor moves. Resetting it
    // in the middle of a hold would leave the ramp generator in hold mode for good.
    if (!moving_ && !guard_.holding()) {
      guard_.reset();
      drv_.resetDecelScale();
    }
    if (guard_.limited()) warn_ |= warn::kRegenLimited;
  }

  // XACTUAL := position measured by the encoder. Standstill only.
  void syncToEncoder() {
    const int32_t x = map_.toUsteps(enc_counts_);
    drv_.setPosition(x);
    smp_.xactual = x;
    lost_.reset();
    warn_ &= static_cast<uint16_t>(~warn::kLostSteps);
  }

  bool driverUsable() const { return rail_.state() == rail::State::Ready && bridge_on_; }
  // The encoder reads, and its counts are tied to the commanded position.
  bool encoderTied() const { return enc_ok_ && map_.synced() && !enc_retie_; }

  const char* stateName(bool supply_ok) const {
    switch (rail_.state()) {
      case rail::State::Fault:  return "fault";
      // Until the rotor has settled and the position is reloaded, moves are refused.
      case rail::State::Ready:  return resync_pending_ ? "starting" : (moving_ ? "moving" : "holding");
      case rail::State::Off:    return supply_ok ? "idle" : "no_supply";
      default:                  return "starting";
    }
  }

 public:
  // ------------------------------------------------------------- commands
  void handle(const char* line, char* reply, size_t size, uint32_t now) {
    Writer w(reply, size);
    cmd::Command c;
    const cmd::Error e = cmd::parse(line, c);
    if (e != cmd::Error::Ok) {
      w.add("err %s", cmd::errorText(e));
      return;
    }

    switch (c.type) {
      case cmd::Type::Enable:
        if (rail_.state() == rail::State::Fault) {
          w.add("err fault %s: send clear first", btstep::faultName(rail_.fault()));
        } else if (!rail_.supplyOk(vbus_mV_)) {
          w.add("err no 20 V supply (VBUS is %.1f V)", vbus_mV_ / 1000.0);
        } else if (alloc_.motor_limit_mA == 0) {
          w.add("err supply budget of %ld mA is too small for the motor", static_cast<long>(budget_mA_));
        } else if (disable_pending_ || reboot_pending_) {
          w.add("err motor is being disabled");
        } else {
          want_on_ = true;
          w.add("ok");
        }
        break;

      case cmd::Type::Disable:
        requestDisable(now);
        w.add("ok");
        break;

      case cmd::Type::Move:
      case cmd::Type::MoveRel: {
        if (!driverUsable()) { w.add("err motor is not enabled"); break; }
        if (disable_pending_ || reboot_pending_) { w.add("err motor is being disabled"); break; }
        if (resync_pending_) { w.add("err motor is still starting: wait for state holding"); break; }
        double deg = c.value;
        if (c.type == cmd::Type::MoveRel) {
          // Relative to the target while positioning, to where the motor is otherwise.
          const motion::Driver::Mode m = drv_.mode();
          const bool has_target = m == motion::Driver::Mode::Idle || m == motion::Driver::Mode::Position;
          deg += units::ustepsToDeg(has_target ? drv_.target() : smp_.xactual);
        }
        if (std::fabs(deg) > units::kMaxPosition_deg) { w.add("err position out of range"); break; }
        drv_.moveTo(static_cast<int32_t>(std::lround(units::degToUsteps(deg))));
        moving_ = true;
        w.add("ok target %.2f deg", deg);
        break;
      }

      case cmd::Type::Velocity:
        if (!driverUsable()) { w.add("err motor is not enabled"); break; }
        if (disable_pending_ || reboot_pending_) { w.add("err motor is being disabled"); break; }
        if (resync_pending_) { w.add("err motor is still starting: wait for state holding"); break; }
        if (std::fabs(c.value) > set_.vmax_rpm) {
          w.add("err above vmax (%ld rpm)", static_cast<long>(set_.vmax_rpm));
          break;
        }
        if (c.value == 0) {
          drv_.stop();  // ends in position mode, holding where it stopped
        } else {
          drv_.run(units::rpmToUstepsPerSec(c.value));
          moving_ = true;
        }
        w.add("ok");
        break;

      case cmd::Type::Stop:
        if (driverUsable()) drv_.stop();
        w.add("ok");
        break;

      case cmd::Type::Status:
        writeStatus(w);
        break;

      case cmd::Type::Clear:
        clearFaults();
        w.add("ok");
        break;

      case cmd::Type::Out:
        // After an OUT eFuse fault the port stays off, and says so, until "out on" is sent again.
        if (c.on && out_.state() == outport::State::Fault) out_rearm_ = true;
        out_armed_ = c.on;
        w.add(c.on ? "ok armed: OUT switches on when a sink is detected" : "ok");
        break;

      case cmd::Type::Set:
        handleSet(c, w);
        break;

      case cmd::Type::Get: {
        size_t n = 0;
        const settings::Key* keys = settings::keys(&n);
        for (size_t i = 0; i < n; ++i)
          w.add("%s%s=%ld", i ? " " : "", keys[i].name, static_cast<long>(set_.*(keys[i].field)));
        break;
      }

      case cmd::Type::Zero:
        if (moving_) { w.add("err stop the motor first"); break; }
        if (enc_ok_) map_.sync(enc_counts_, 0);
        if (driverUsable()) drv_.setPosition(0);
        x_saved_ = 0;
        smp_.xactual = 0;
        lost_.reset();
        w.add("ok");
        break;

      case cmd::Type::Sync:
        if (moving_) { w.add("err stop the motor first"); break; }
        if (!encoderTied() || !enc_fresh_) { w.add("err no valid encoder reading"); break; }
        if (!driverUsable()) { w.add("err motor is not enabled"); break; }
        syncToEncoder();
        w.add("ok");
        break;

      case cmd::Type::Wifi:
        if (moving_) { w.add("err stop the motor first"); break; }  // flash write ahead
        if (!c.on) {
          wifi::forget();  // queued to the Wi-Fi task, see wifi.cpp
          w.add("ok wifi off");
        } else if (wifi::setCredentials(c.text1, c.text2)) {
          w.add("ok connecting to %s", c.text1);
        } else {
          w.add("err wifi could not be started");
        }
        break;

      case cmd::Type::Pd:
        writePd(w);
        break;

      case cmd::Type::Reboot:
        requestDisable(now);  // ramps down first if the motor is moving
        reboot_pending_ = true;
        reboot_t_ = now;
        w.add("ok rebooting");
        break;

      case cmd::Type::Help:
        w.add("%s", cmd::kHelpText);
        break;
    }
  }

 private:
  void handleSet(const cmd::Command& c, Writer& w) {
    if (moving_) { w.add("err stop the motor first"); return; }  // flash write ahead
    const bool needs_off = !strcmp(c.key, "shaft") || !strcmp(c.key, "stealth");
    if (needs_off && rail_.state() != rail::State::Off && rail_.state() != rail::State::Fault) {
      w.add("err disable the motor first");
      return;
    }
    switch (settings::set(set_, c.key, c.value)) {
      case settings::SetResult::UnknownKey: {
        w.add("err unknown key; keys:");
        size_t n = 0;
        const settings::Key* keys = settings::keys(&n);
        for (size_t i = 0; i < n; ++i) w.add(" %s", keys[i].name);
        return;
      }
      case settings::SetResult::NotInteger:
        w.add("err value must be a whole number");
        return;
      case settings::SetResult::OutOfRange: {
        const settings::Key* k = settings::find(c.key);
        w.add("err %s must be %ld to %ld (%s)", k->name, static_cast<long>(k->min),
              static_cast<long>(k->max), k->unit);
        return;
      }
      case settings::SetResult::Ok:
        break;
    }
    const bool stored = config::save(set_, c.key);

    // Apply what can be applied live.
    map_.setDirection(set_.enc_dir);
    if (!strcmp(c.key, "encdir") && enc_ok_)
      map_.sync(enc_counts_, have_sample_ ? smp_.xactual : x_saved_);
    if (driverUsable()) {
      if (!strcmp(c.key, "hold"))
        current_incomplete_ = !drv_.setCurrent(applied_mA_, set_.hold_pct, true);
      drv_.setLimits(set_, applied_mA_, vbus_mV_);
      // "current" reaches the driver through the budget on the next 10 ms pass.
    }
    int32_t v = 0;
    settings::get(set_, c.key, &v);
    w.add("ok %s=%ld%s", c.key, static_cast<long>(v), stored ? "" : " (not stored: flash error)");
  }

  void writeStatus(Writer& w) {
    const bool supply_ok = rail_.supplyOk(vbus_mV_);
    w.add("{\"fw\":\"%s\",\"state\":\"%s\",\"fault\":\"%s\",\"warn\":[", BTSTEP_FW_VERSION,
          stateName(supply_ok), btstep::faultName(rail_.fault()));
    static const struct { uint16_t bit; const char* name; } kWarn[] = {
        {warn::kLostSteps, "lost_steps"},       {warn::kRegenLimited, "regen_limited"},
        {warn::kCurrentDerated, "current_derated"}, {warn::kEncoderInvalid, "encoder_invalid"},
        {warn::kMagnetField, "magnet_field"},   {warn::kOverTempWarn, "overtemp_warning"},
        {warn::kNoPdInfo, "no_pd_info"},        {warn::kOvUnverified, "ov_unverified"},
    };
    bool first = true;
    for (const auto& k : kWarn) {
      if (!(warn_ & k.bit)) continue;
      w.add("%s\"%s\"", first ? "" : ",", k.name);
      first = false;
    }
    w.add("],\"vbus_v\":%.2f,\"vmot_v\":%.2f", vbus_mV_ / 1000.0, vmot_mV_ / 1000.0);

    const int32_t pd_mV = !pd_.contract ? 0
                          : (pd_.contract_mV ? pd_.contract_mV : nearestPdLevel_mV(vbus_mV_));
    w.add(",\"pd\":{\"chip\":%s,\"contract\":%s,\"pg\":%s,\"mv\":%ld,\"ma\":%ld}",
          pd_.present ? "true" : "false", pd_.contract ? "true" : "false",
          hal::pdGood() ? "true" : "false", static_cast<long>(pd_mV),
          static_cast<long>(pd_.source_mA));
    w.add(",\"budget_ma\":%ld,\"own_ma\":%ld,\"headroom_ma\":%ld", static_cast<long>(budget_mA_),
          static_cast<long>(alloc_.own_mA), static_cast<long>(alloc_.headroom_mA));

    const int32_t x = have_sample_ ? smp_.xactual : x_saved_;
    w.add(",\"motor\":{\"rail\":\"%s\",\"moving\":%s,\"pos_deg\":%.2f,\"target_deg\":%.2f,"
          "\"vel_rpm\":%.1f,\"current_ma\":%ld,\"decel_rpm_s\":%ld,\"decel_scale\":%.3f",
          rail::stateName(rail_.state()), moving_ ? "true" : "false", units::ustepsToDeg(x),
          units::ustepsToDeg(driverUsable() ? drv_.target() : x),
          units::ustepsPerSecToRpm(tmc5240::regToVelocity(have_sample_ ? smp_.vactual : 0)),
          static_cast<long>(driverUsable() ? drv_.runCurrent_mA() : 0),
          static_cast<long>(drv_.effectiveDecel_rpm_s()), guard_.decelScale_q8() / 256.0);
    if (driverUsable()) {
      w.add(",\"driver\":\"0x%02X\",\"temp_c\":%.1f,\"vs_v\":%.2f,\"drv_status\":\"0x%08lx\","
            "\"diag\":[%d,%d],\"ov_idle\":%d",
            tmc_version_, temp_dC_ / 10.0, tmc_vs_mV_ / 1000.0,
            static_cast<unsigned long>(drv_status_), hal::diag0Low() ? 0 : 1,
            hal::diag1Low() ? 0 : 1, ov_idle_);
    }
    w.add("}");

    w.add(",\"enc\":{\"ok\":%s,\"align\":%d", enc_ok_ ? "true" : "false", aligner_.offset());
    if (enc_ok_) {
      static const char* const kField[] = {"ok", "too_strong", "too_weak", "?"};
      w.add(",\"deg\":%.2f,\"pos_deg\":%.2f,\"dev_deg\":%.2f,\"field\":\"%s\"",
            enc_frame_.angle * 360.0 / mt6701::kCountsPerRev,
            units::ustepsToDeg(map_.toUsteps(enc_counts_)), units::ustepsToDeg(lost_.deviation()),
            kField[static_cast<int>(enc_frame_.field())]);
    }
    w.add("}");

    w.add(",\"out\":{\"armed\":%s,\"state\":\"%s\",\"reason\":\"%s\",\"cc_mv\":[%ld,%ld]}",
          out_armed_ ? "true" : "false", outport::stateName(out_.state()),
          outport::reasonName(out_.reason()), static_cast<long>(cc1_mV_), static_cast<long>(cc2_mV_));

    char ip[20];
    wifi::ip(ip, sizeof(ip));
    // Raw eFuse fault lines (VMOT, OUT): 0 = low. Low is also normal while one blocks
    // reverse current, for example VMOT while the motor brakes.
    w.add(",\"flt\":[%d,%d],\"aux\":%d,\"wifi\":{\"configured\":%s,\"ip\":\"%s\"}}",
          hal::vmotFault() ? 0 : 1, hal::outFault() ? 0 : 1, hal::auxHigh() ? 1 : 0,
          wifi::configured() ? "true" : "false", ip);
  }

  void writePd(Writer& w) {
    if (!pd_.present) {
      w.add("CH224Q does not answer on I2C; pg=%d vbus_mv=%ld", hal::pdGood() ? 1 : 0,
            static_cast<long>(vbus_mV_));
      return;
    }
    w.add("chip=0x%02X status=0x%02X pd=%d bc=%d qc2=%d qc3=%d epr=%d pg=%d source_ma=%ld vbus_mv=%ld "
          "budget_ma=%ld",
          pd_.addr, pd_.raw_status, pd_.status.pd, pd_.status.bc, pd_.status.qc2, pd_.status.qc3,
          pd_.status.epr_active, hal::pdGood() ? 1 : 0, static_cast<long>(pd_.source_mA),
          static_cast<long>(vbus_mV_), static_cast<long>(budget_mA_));
    if (pd_.npdo) {
      w.add(" contract_mv=%ld levels=", static_cast<long>(pd_.contract_mV));
      for (int i = 0; i < pd_.npdo; ++i) {
        if (pd_.pdo[i].fixed)
          w.add("%s%ldmV/%ldmA", i ? "," : "", static_cast<long>(pd_.pdo[i].mV),
                static_cast<long>(pd_.pdo[i].mA));
        else
          w.add("%s(variable)", i ? "," : "");
      }
    } else if (pd_.contract) {
      w.add(" levels=unreadable");
    }
  }

  // ---------------------------------------------------------------- state
  settings::Settings set_;
  rail::Fsm rail_;
  outport::Fsm out_;
  regen::Guard guard_;
  motion::Driver drv_;
  motion::Sample smp_;
  pd::Info pd_;
  power::Allocation alloc_;

  mt6701::Aligner aligner_;
  mt6701::TurnTracker turns_;
  mt6701::Frame enc_frame_;
  loststep::PositionMap map_;
  loststep::Detector lost_;
  int64_t enc_counts_ = 0;
  uint32_t enc_ok_ms_ = 0;
  bool enc_ok_ = false;          // a valid frame within the last 50 ms
  bool enc_fresh_ = false;       // the most recent read gave a valid frame

  int32_t vbus_mV_ = 0, vmot_mV_ = 0, cc1_mV_ = 0, cc2_mV_ = 0;
  int32_t budget_mA_ = 0, applied_mA_ = 0;
  int32_t x_saved_ = 0;          // position kept while the driver is off
  int32_t temp_dC_ = 0, tmc_vs_mV_ = 0;
  uint32_t drv_status_ = 0, fault_gstat_ = 0, gstat_base_ = 0;
  uint8_t tmc_version_ = 0;
  uint16_t warn_ = 0;

  bool want_on_ = false;         // the user asked for the motor rail
  bool out_armed_ = false;       // never armed at boot
  bool bridge_on_ = false;
  bool moving_ = false;
  bool have_sample_ = false;     // smp_ holds a reading from the running driver
  bool disable_pending_ = false; // ramping down before the rail goes off
  bool resync_pending_ = false;  // reload XACTUAL from the encoder after the bridge came on
  bool enc_retie_ = false;       // encoder came back while the driver runs: re-tie at standstill
  bool ov_verified_ = false;
  int  ov_idle_ = 1;
  bool reboot_pending_ = false;
  bool wifi_forget_pending_ = false;
  bool out_rearm_ = false;       // "out on" after an OUT fault: disarm for one step
  bool current_incomplete_ = false;  // run current clamped by the range: retry at standstill
  bool pd_polled_ = false;
  bool btn_down_ = false, btn_long_ = false;

  uint32_t t_pd_ = 0, t_drvstat_ = 0, t_temp_ = 0;
  uint32_t disable_t_ = 0, resync_at_ = 0, reboot_t_ = 0, btn_t_ = 0;
};

void taskEntry(void* arg) {
  static_cast<Controller*>(arg)->run();
}

}  // namespace

void start(const settings::Settings& s) {
  static Controller ctl(s);
  s_queue = xQueueCreate(4, sizeof(Request*));
  s_log = xQueueCreate(16, sizeof(LogLine));
  xTaskCreatePinnedToCore(logTask, "ctl_log", 3072, nullptr, 2, nullptr, 0);
  // Core 1: the radio stacks live on core 0.
  xTaskCreatePinnedToCore(taskEntry, "control", 8192, &ctl, 10, &s_task, 1);
  hal::wakeOnFaultLines(s_task);
}

void execute(const char* line, char* reply, size_t reply_size) {
  if (!reply || reply_size == 0) return;
  reply[0] = '\0';
  if (!s_queue || !line) {
    snprintf(reply, reply_size, "err not ready");
    return;
  }
  StaticSemaphore_t storage;
  Request r = {line, reply, reply_size, xSemaphoreCreateBinaryStatic(&storage)};
  Request* p = &r;
  xQueueSend(s_queue, &p, portMAX_DELAY);
  // The control task always answers (it is watchdog-supervised), so wait without a
  // timeout: giving up would leave it writing into a reply buffer that is gone.
  xSemaphoreTake(r.done, portMAX_DELAY);
  vSemaphoreDelete(r.done);
}

}  // namespace controller
