// Board support: GPIO set-up with safe boot states, the ADC, and pin helpers.
#pragma once

#include <cstdint>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "status_led.h"

namespace hal {

// Must be the first thing app_main does. Drives every enable line to its safe level
// before it is made an output:
//   OUT_EN low, VMOT_EN low  (both eFuses off)
//   TMC_SLEEPN low           (driver asleep; the pin must not be high without VMOT)
//   TMC_DRV_ENN high         (bridge off)
//   TMC_CSN, ENC_CSN high    (TMC_CSN has no pull-up on the board)
// and turns on the internal pull-ups of the six open-drain inputs.
// From a power-on (or brownout) reset until this runs, the board's own resistors hold
// the same states (R32 4.7k, R9 100k, R17 10k and the pull-down inside the TMC5240).
void initSafe();

// A panic, a watchdog reset and esp_restart() reset only the CPUs on the ESP32-S3: the
// GPIO output latches keep their levels until initSafe() runs in the next boot. This
// installs the hooks that drive the four enable lines safe first in each of those cases.
// (The panic and task-watchdog hooks are linked in; this adds the restart hook.)
void installResetGuards();

// ADC1 with factory calibration. False if the ADC could not be set up; readings are then 0,
// which keeps the motor rail and the OUT port off.
bool initAdc();
// Voltage at an ADC pin in mV, averaged over `samples` conversions.
int32_t adcPin_mV(int channel, int samples = 1);

// Outputs
void setVmotEn(bool on);
void setOutEn(bool on);
void setSleepN(bool awake);
void setBridge(bool on);       // drives TMC_DRV_ENN low for on
void setLed(led::Color c);

// Inputs. The *Fault and pdGood helpers return true when the open-drain line is low.
bool vmotFault();
bool outFault();
bool pdGood();
bool diag0Low();
bool diag1Low();
int  ovLevel();                // raw level; the polarity is learned by a self-test
bool auxHigh();
bool buttonPressed();

// Wake the given task (task notification) on any edge of TMC_OV, TMC_DIAG0,
// VMOT_FLTn or OUT_FLTn, so it reacts without waiting for its next tick.
void wakeOnFaultLines(TaskHandle_t task);

uint32_t millis();

}  // namespace hal
