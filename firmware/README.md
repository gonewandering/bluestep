# BT-Step firmware

Firmware for the BT-Step PCB v0.2 (ESP32-S3-MINI-1U, TMC5240, MT6701, CH224Q, 2 × TPS259470).

**Status: v0.1.0. It builds, and 103 host-side tests pass. It has never run on a board, because no board exists yet.** See [Untested](#untested-for-lack-of-hardware) and the [bring-up checklist](#bring-up-checklist).

## Framework: ESP-IDF

ESP-IDF 5.5.3, through PlatformIO's official `espressif32` platform (pinned to 6.13.0). Reasons, in order of weight:

1. **UART0 has to stay off.** `OUT_FLTn` is on GPIO44, which is UART0 RX. The Arduino core ships a prebuilt IDF configuration with the console on UART0; under ESP-IDF the console is moved to the native USB port in `sdkconfig.defaults` and nothing ever claims GPIO44.
2. **Nothing runs before our pin set-up except the IDF start-up itself.** `app_main` begins with `hal::initSafe()`. There is no Arduino core initialisation in between that could touch pins.
3. **The configuration is ours**: NimBLE instead of Bluedroid (leaves room for Wi-Fi), 1 ms tick for the control loop, task watchdog that resets the chip. With Arduino these are fixed by the prebuilt libraries.
4. **No third-party libraries.** BLE, Wi-Fi, HTTP server, NVS, ADC calibration are all IDF components.
5. PlatformIO's official platform carries a current ESP-IDF but only Arduino core 2.x; Arduino 3.x needs a community fork.

The cost is more code for BLE and Wi-Fi than Arduino would need.

## Build, test, flash

```bash
cd firmware
```

```bash
pio run
```

```bash
pio test -e native
```

```bash
pio run -t upload
```

```bash
pio device monitor
```

- The first `pio run` downloads the toolchain and ESP-IDF (about 2 GB) and takes a few minutes.
- `pio test -e native` runs on the computer, no board needed. It has two kinds of test:
  - Unit tests of the logic in `lib/btstep_core`: power budget, the two power state machines, TMC5240 register encoding, MT6701 frame and CRC decoding, braking model, command parser.
  - `test_sim`: the real control code (`src/controller.cpp`, `src/motion.cpp`) running against a simulated board. The simulated pins check the ordering rules on every edge (SLEEPN never high without VMOT, no SPI before the wake time, bridge off before SLEEPN, and so on), in scripted scenarios and under random commands and faults.
- **First flash: hold BOOT while plugging in USB**, then release it and run the upload. A blank ESP32-S3 does not stay in download mode by itself. If the board does not start after the upload, unplug it and plug it in again without BOOT. Later uploads need no button.
- Flashing uses the board's USB-C **IN** port. A computer port gives 5 V only: the radio and the console work, the motor stays off.
- After editing `sdkconfig.defaults`, delete `sdkconfig.btstep` so it is regenerated.

## Layout

| Path | What |
|---|---|
| `include/board.h` | Every GPIO and board constant. Plain C++, shared with the tests |
| `lib/btstep_core/src/` | Hardware-independent logic, all of it unit-tested |
| `src/hal.*` | GPIO set-up with safe boot states, ADC |
| `src/drivers.*` | CH224Q (I2C), TMC5240 (SPI), MT6701 (SSI) bus access |
| `src/motion.*` | TMC5240 start-up and ramp generator use |
| `src/controller.*` | The control task: owns the hardware, runs the state machines, executes commands |
| `src/transport_ble.c`, `src/wifi.*`, `src/usb_console.*` | The three command transports |
| `test/` | Host tests (Unity), one folder per suite. `test/test_sim/` holds the simulated board and stand-ins for the few ESP-IDF headers the control code includes |
| `partitions.csv` | 8 MB flash, two 3 MB app slots (ready for OTA, which is not implemented) |

Pin numbers come from `docs/spec.md` section 7 and were checked against `hardware/kicad/gen/netlist.json` (ESP32 module U1). **The two agree on every pin**, so nothing had to be overridden.

## What is implemented

**Board support.**
- `hal::initSafe()` is the first statement of `app_main`. It writes each level before making the pin an output: OUT_EN low, VMOT_EN low, SLEEPN low, DRV_ENN high, both chip selects high. It enables the internal pull-ups on the six open-drain inputs. From a power-on reset until then, the board's own resistors hold the same states.
- A panic, a watchdog reset and a software restart reset only the CPUs of an ESP32-S3; the GPIO outputs keep their levels until the next boot reaches `initSafe()`. So the same four lines are also driven safe by direct register writes at the start of every panic, in the task-watchdog interrupt, and before every restart (`src/hal.cpp`). The watchdog fires if the control task stalls for 2 s. This is rule 10 in `docs/design-review.md`.

**Power.**
- VBUS and VMOT are read on ADC1 (factory calibration, 100k/10k dividers), the CH224Q over I2C at 100 kHz (0x22, falling back to 0x23).
- The motor rail state machine (`rail_fsm`) raises VMOT_EN only with VBUS between 18.0 and 22.5 V, waits for VMOT to reach VBUS, raises SLEEPN, waits 5 ms, then has the driver initialised. Every pass through this sequence initialises the TMC5240 from scratch.
- Faults latch and switch bridge, driver and rail off: VMOT eFuse fault, rail did not come up, rail or supply lost, supply too high, driver not answering, driver reset, driver error, overtemperature, VMOT overvoltage. `clear` releases them.
- The eFuse fault lines need care: the TPS259470 also pulls FLT low while it blocks reverse current (its datasheet, table 7-3), which is every time the braking motor lifts VMOT above VBUS. VMOT_FLTn therefore counts as a fault only while VMOT is at least 1 V under VBUS, for 20 ms. OUT_FLTn, which has no voltage to compare against, has to stay low for 20 ms. This is rule 9 in `docs/design-review.md`.
- Budget (`power_budget`): the source current comes from CH224Q register 0x50 (capped at 3 A), or from `set budget` on a chained unit, which has no PD contract of its own. The motor's run current is reduced until this unit's worst-case input fits. This is accounting from the numbers in `docs/spec.md` section 5: **the board measures no current**. The CH224Q is read twice a second, but not while the motor moves (an I2C read would take the control loop's eyes off VMOT); the supply voltage is watched all the time.

**Chain OUT port** (`out_port`). Off at boot and after every reset. It switches on only when the user has sent `out on`, exactly one OUT CC line reads a sink pull-down (0.8 to 2.6 V) for 150 ms, the supply is in the 20 V window, and the budget has room for a downstream unit next to the motor at full current. It switches off when the sink is gone for 30 ms, when the supply or budget goes, and on an OUT eFuse fault, which latches until `out on` is sent again.

**TMC5240.**
- Start-up after each wake: version check, flags cleared, 3 A range with GLOBAL_SCALER 181 (1.2 A RMS with the 15k resistor), SpreadCycle with the reset-default timing written out, 256 microsteps, position loaded in hold mode, read-back of GCONF, CHOPCONF and XACTUAL.
- Motion uses the chip's ramp generator: position moves, velocity mode, ramped stop. Position is in degrees, speed in rpm.
- DIAG0 and the SPI status byte are checked at 100 Hz; shorts, charge-pump undervoltage, overtemperature and unexpected resets become faults.
- The OV output's threshold is set to 23 V. Its polarity is measured at every start-up by moving the threshold below VMOT for a moment.

**VMOT under 23 V** (`regen`).
- A model limits deceleration: braking power above the winding copper loss charges the 47 µF capacitor, and the limit keeps that under 22 V with a factor 2 margin. It needs the load inertia (`set inertia`, default 1000 g·cm², about 20 × the bare rotor).
- A guard reads VMOT at 1 kHz while the driver is awake. At 22 V (or 1 V above the supply, if that is higher) it stops decelerating (ramp generator to hold mode, so the motor draws power again) and resumes at half the deceleration once VMOT is 0.5 V lower. At 23 V, or when TMC_OV asserts, it switches the bridge off and latches `overvoltage`.

**MT6701.** 24-bit SSI frames at 1 kHz with CRC check, field-strength and loss-of-track flags, multi-turn counting. The bit position of the frame inside the SPI capture is found automatically.
- The encoder keeps counting while the motor rail is off, so the position survives `disable` and `enable`.
- When the bridge switches on, the rotor pulls into the nearest full step. The position is reloaded from the encoder 0.3 s later; until then `state` is `starting` and moves are refused.
- Lost-step check: if encoder and commanded position differ by more than 3.6° (plus an allowance for speed) for 5 samples, the motor is stopped and `lost_steps` is reported. `sync` reloads the commanded position from the encoder.

**Control.** One text command per line, the same on all three transports. Settings are stored in flash.

| Command | Effect |
|---|---|
| `enable` / `disable` | Motor rail on and holding (ready for moves once `state` is `holding`, about 0.4 s) / ramp down, then bridge and rail off |
| `move <deg>` / `movr <deg>` | Absolute / relative position move |
| `vel <rpm>` | Run at a signed speed, up to `vmax` |
| `stop` | Ramp to standstill and hold |
| `status` | One line of JSON: state, fault, warnings, voltages, PD, budget, motor, encoder, OUT port |
| `clear` | Clear a latched fault and the warnings |
| `out on` / `out off` | Arm / disarm the chain OUT port |
| `set <key> <value>` / `get` | Change / list settings |
| `zero` / `sync` | Call this position 0 / reload the position from the encoder |
| `wifi <ssid> <password>` / `wifi off` | Store a network and connect / forget it |
| `pd` | What the CH224Q reports |
| `reboot`, `help` | |

Settings: `current` (mA RMS, 200 to 1700), `hold` (%), `vmax` (rpm), `accel`, `decel` (rpm/s, up to 5000), `inertia` (g·cm²), `encdir` (±1), `shaft` (0/1), `budget` (mA, 0 = from PD), `chain` (units downstream), `stealth` (0/1).

| Transport | How |
|---|---|
| BLE | Advertises as `BT-Step-XXXX`. Nordic UART Service: write commands to `6E400002-…`, replies arrive as notifications on `6E400003-…`. Works with nRF Connect or any BLE serial terminal. A command without a newline runs after 0.3 s |
| Wi-Fi | Off until `wifi <ssid> <password>` has been sent over BLE or USB. Then `GET /status` and `POST /cmd` (body = one command) on port 80. The address is in `status` |
| USB serial | Type commands into `pio device monitor` |

**LED.** Blue blinking: no 20 V supply. Blue: 20 V, motor off. Green: enabled. Green blinking: moving or starting. Yellow instead of green: a warning. Red blinking: fault.

**BOOT button.** Short press: stop and disable the motor, or clear a fault. Held 3 s: disable the motor and forget the Wi-Fi network. While the motor is ramping down for a disable, new `move`, `vel` and `enable` commands are refused, so a host that keeps sending cannot undo the button.

## Untested for lack of hardware

Nothing has run on an ESP32. `src/hal.cpp`, `src/drivers.cpp`, the three transports and `src/main.cpp` have only been compiled. The control code has run only against the simulated board, which behaves the way the datasheets and the assumptions below say the chips behave: it can show that the firmware is consistent with those assumptions, not that the assumptions are right. These need a board to confirm:

| Assumption | Where it comes from | Checked in bring-up step |
|---|---|---|
| TMC5240 register addresses and fields | Analog Devices TMC-API header | 4 |
| Ramp units: speed = reg × 12.5 MHz / 2²⁴, acceleration = reg × (12.5 MHz)² / 2⁴¹ | TMC5xxx family formulas. **The TMC5240 datasheet could not be downloaded** (analog.com timed out) | 5 |
| Current scale: 36 A·kΩ / 15 kΩ = 2.4 A peak in the 3 A range | `docs/design-review.md` rule 4 | 5 |
| Supply ADC 9.732 mV/LSB, temperature (adc − 2038) / 7.7 | Consistent with the reset defaults quoted in the TMC-API header | 4 |
| OV output polarity, and that it follows OTW_OV_VTH | Unknown; measured by the start-up self-test | 4 |
| DIAG0 is open-drain, active low, and may also signal ramp events | TMC-API comments; the code reads the flags rather than trusting the pin | 4 |
| Acceleration registers are 18 bits wide | TMC-API masks (one comment says 16). Settings are capped so 16 bits suffice | — |
| MT6701 frame starts one bit into the capture in SPI mode 2 | Datasheet timing diagram; found automatically, offsets 0 to 2 | 2 |
| CH224Q answers at 0x22; layout of the source-capability block at 0x60 | Datasheet gives the address as "0x22 or 0x23" and no layout. Both layouts tried, rejected unless the first entry is 5 V | 3 |
| What the CH224Q does with 20 V and no PD source (a chained unit) | Unknown (`docs/design-review.md`, "Not verified") | 6 |
| ADC accuracy and noise with the radio on, CC thresholds | Datasheets | 3, 6 |
| eFuse FLT timing: low during reverse blocking, 20 ms debounce is enough to tell a fault from it | TPS25947 datasheet table 7-3 | 5, 6 |
| Braking model and guard thresholds | Calculation only | 5 |
| The panic, watchdog and restart hooks really leave the enable lines low | Checked in the linked binary only (the panic path calls the hook first, from RAM) | 4 |
| BLE and Wi-Fi together, range with the FPC antenna | — | 2 |

## Not implemented, and known limits

- **No authentication.** Anyone in BLE range, or on the Wi-Fi network, can command the motor and arm the OUT port.
- **The OUT port cannot tell a BT-Step unit from any other USB-C sink** (design review finding 4). Once armed, whatever presents a pull-down gets 20 V. Plug OUT only into another unit's IN.
- A chained unit cannot know what the head unit's supply can spare. Until `set budget` is sent it assumes 1000 mA: enough for its own motor, not for enabling its OUT port.
- Velocity mode has no timeout. If the connection drops, the motor keeps running until `stop`, the BOOT button or power-off.
- A change in what the PD source offers is noticed only at the next standstill.
- Lost steps are detected, not corrected.
- Not started: StallGuard homing, the AUX endstop (the pin is only reported), ESP-NOW synchronised moves, OTA, mDNS, temperature derating. StealthChop can be switched on but is untuned.
- Settings and Wi-Fi commands are refused while the motor moves: a flash write stalls both CPU cores for milliseconds.
- `shaft` reverses the motor relative to the encoder, so `encdir` has to be flipped with it.

## Bring-up checklist

Follows the order in `docs/design-review.md`. Use a bench supply limited to 100 mA before any USB-C charger. `status` and `pd` are typed into `pio device monitor`.

**1. 5 V on VBUS, no firmware.**
- [ ] +3V3 is 3.3 V.
- [ ] OUT VBUS and VMOT stay at 0 V. OUT_EN (U7 pin 1) is about 0.3 V.

**2. Flash over USB (BOOT held while plugging in), then check the encoder.**
- [ ] The log shows `BT-Step firmware 0.1.0`; the LED blinks blue.
- [ ] OUT VBUS and VMOT are still 0 V with firmware running.
- [ ] `status`: `state` is `no_supply`, `vbus_v` about 5. `enable` answers `err no 20 V supply`.
- [ ] Magnet held over the board centre: `enc.ok` true, `field` is `ok`, `enc.deg` runs 0 to 360 as the magnet turns. Note `enc.align` (1 expected).
- [ ] Without the magnet: `encoder_invalid` or `magnet_field` appears in `warn`.
- [ ] BLE: `BT-Step-XXXX` is visible; `status` over the UART service answers.

**3. USB-C charger: PD negotiates 20 V before VMOT_EN is ever raised.**
- [ ] VMOT stays at 0 V (measure it) while VBUS goes to 20 V. LED turns steady blue.
- [ ] `status`: `vbus_v` matches a multimeter within 3 %; `pd.contract` and `pd.pg` true.
- [ ] `pd`: note the address, `source_ma` and whether `levels=` lists the charger's voltages or says `unreadable`.
- [ ] On a 5 V-only charger: `enable` is refused.

**4. Enable VMOT with no motor: the driver answers on SPI.**
- [ ] `enable`: VMOT goes to 20 V. With a scope: SLEEPN rises after VMOT is up, DRV_ENN falls last.
- [ ] Log: `TMC5240 awake: version 0x40` and `driver configured`. No `ov_unverified` in `warn`; note `motor.ov_idle`.
- [ ] `status`: `motor.vs_v` (the driver's own reading) matches `vmot_v`; `temp_c` is plausible; `diag` is `[1,1]`.
- [ ] `disable`, then `enable` again: the driver is configured again (same log lines).
- [ ] With the motor enabled, `reboot`: VMOT goes to 0 V before the restart and stays there afterwards.
- [ ] `status` shows `flt` as `[1,1]` (both eFuse fault lines high).

**5. Motor at low current, then raise it.**
- [ ] Before plugging in: each coil pair measured with a multimeter (connector pins 1-2 and 3-4).
- [ ] `set current 300`, `enable`, `move 360`: the shaft makes one turn.
- [ ] `enc.pos_deg` follows `motor.pos_deg`. If it runs the other way (`lost_steps` appears): `set encdir -1`, `clear`.
- [ ] `vel 60`: one turn per second by stopwatch over 10 turns. This checks the ramp unit formulas.
- [ ] Current in steps (600, 900, 1200): watch `temp_c`. Measure a coil current if a clamp is at hand.
- [ ] Stops from rising speeds: watch `vmot_v` and for `regen_limited`. With a real load, set `inertia` first.
- [ ] With a scope on VMOT_FLTn during a hard stop: it goes low while VMOT is above VBUS (reverse blocking) and no `vmot_efuse` fault follows.
- [ ] Hold the shaft during a slow move: `lost_steps` is reported and the motor stops.

**6. Chain a second board last, IN to OUT only.**
- [ ] Upstream `out on`: `out.state` is `detecting`, OUT VBUS still 0 V.
- [ ] Plug in the downstream unit: one `cc_mv` value drops to about 1700, `out.state` becomes `on`, OUT VBUS is 20 V.
- [ ] Downstream `status` and `pd`: note what its CH224Q reports with no PD source. This is the open question from the design review.
- [ ] Downstream `set budget <mA>` to what the charger can spare, then `enable`.
- [ ] Unplug the cable: upstream OUT VBUS goes to 0 V and `out.state` returns to `detecting`.
