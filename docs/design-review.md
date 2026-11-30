# BT-Step PCB v0.2: design review

Date: 2026-11-24. Reviewed: `hardware/kicad/bt-step.kicad_pcb` and `hardware/kicad/gen/netlist.json`, as exported to `hardware/kicad/fab/`.

**Status: findings 1 to 3 and 7 are fixed, and the fab files in `hardware/kicad/fab/` are re-exported (2026-11-24).** As reviewed, the board would have put 20 V on the OUT port before any firmware ran, and four bottom-side parts would have been fitted reversed. Files exported before this date must not be ordered.

- The three fixes are value changes only. The copper is unchanged: tracks, vias, zones, footprint positions and every Gerber layer are identical to the reviewed board. ERC, DRC and parity are clean after the change.
- The chain output and the motor rail also lack protection parts (findings 4 to 6). Those need new parts and re-routing. The recommendation is to leave them for v0.3 and treat the OUT port as experimental on this revision.
- Everything else checked out: every IC pin, part value and voltage rating was compared with its datasheet.

## How the board was checked

| Check | Result |
|---|---|
| KiCad ERC (schematic rules) | 0 violations |
| KiCad DRC (clearances, shorts, unconnected) | 0 errors, 0 unconnected, 6 cosmetic silkscreen warnings |
| Schematic-to-board parity | Clean |
| Net of every pad on the board against the netlist | All 283 pads match |
| ESP32-S3, TMC5240, MT6701, USBLC6, LED: every pin against the datasheet | Independent reviewer; findings below, each re-checked against the datasheet text |
| Reset and power-up state of every control line | ESP32-S3 datasheet v2.2, tables 2-1 and 2-2 |
| Power planes: resistance and current crowding | Calculated from the real filled copper; see Layout |
| CH224Q, TPS62933, 2 × TPS259470, USB-C ports: pins, values, voltage ratings, behaviour | Second independent reviewer; findings below, key numbers re-checked |
| Part rotations in JLCPCB's placement preview, both sides | Done on 2026-11-24 with the corrected files. It found finding 7, now fixed |

## What changed after the review

| Part | Was | Now | Finding |
|---|---|---|---|
| R32 | 100 kΩ | 4.7 kΩ (C25900) | 1 |
| R21 | 10 kΩ | Not fitted; pads remain | 2 |
| C12 | 1 µF | 2.2 µF, 6.3 V X5R (C12530) | 3 |

The BOM now has 39 lines and 70 placed parts. The corrected files were uploaded to JLCPCB on 2026-11-24: all 39 lines matched. The order is saved in the cart at $268.89 before shipping, with both JLCPCB approval steps switched on (`docs/jlcpcb-quote.md`). The old cart item was deleted.

## Must fix before ordering (fixed)

### 7. Bottom-side parts at 0 or 180 degrees were turned half round

Found in JLCPCB's placement preview after the review, not by the review itself.

- JLCPCB reads bottom-side rotation mirrored compared with KiCad's placement export. Parts at 90 degrees came out right; parts at 0 or 180 degrees came out reversed.
- Affected: the buck regulator U5, both eFuses U6 and U7, and the TVS diode D2. Reversed, D2 would short the motor rail and the three ICs would not work.
- The first upload of 2026-11-23, and the order saved in the cart from it, had this error.

Fix: `export_fab.py` now writes bottom-side rotation as 180 minus KiCad's value. With the new file, every oriented part on both sides matches the board's pin 1 in the preview.

### 1. The OUT port powers up live

- OUT_EN is on ESP32 GPIO39 (MTCK, module pin 35).
- The ESP32-S3 enables a weak pull-up on that pin after every reset, unless the pad-JTAG eFuse has been burnt. It is unburnt by default (datasheet table 2-1, note 7). The pull-up is 45 kΩ typical.
- Against R32 (100 kΩ to ground) the line sits at about 2.3 V. The eFuse U7 turns on at 1.2 V.
- Effect: U7 passes VBUS (5 V, then 20 V) to the OUT port from reset until firmware drives the pin low. On a board with blank flash, or in download mode, it stays on. Whatever is plugged into OUT gets 20 V with no negotiation.

Fix: change R32 from 100 kΩ to 4.7 kΩ. The part is already on the BOM (R37, R38). The line then idles at about 0.3 V, and stays under the 1.18 V minimum threshold even if the pull-up were three times stronger than typical. No routing change.

Alternative: move OUT_EN to GPIO14, which is free and has no reset pull-up. That needs re-routing.

VMOT_EN (GPIO12) does not have this problem: no pull-up at reset, and its power-up glitch is low-going.

## Should fix (fixed)

### 2. SLEEPN is pulled to 3.3 V while the driver has no supply

- R21 pulls TMC5240 SLEEPN to +3V3. The pin's absolute maximum is VS + 0.3 V, and VS (VMOT) is off at every boot.
- R21 limits the current to 0.33 mA, so damage is unlikely. If firmware drove GPIO48 high with VMOT off, nothing would limit it.

Fix: do not fit R21. The pin has an internal pull-down, so the driver then sleeps by default, which is the safer state. Firmware raises SLEEPN only after VMOT is up.

### 3. C12 on the TMC5240 1.8 V regulator is too small

The datasheet asks for 2.2 µF or larger on VDD1V8. C12 is 1 µF. Fit 2.2 µF in the same 0402 footprint.

## Robustness gaps that need new parts (v0.3)

None of these stops a single unit working. They matter once boards are chained or the motor is decelerated hard.

### 4. The OUT port gives 20 V to anything that looks like a USB-C device

- The only check before OUT is enabled is a pull-down (Rd) on a CC line. A phone, or a USB-C to micro-B cable, presents the same pull-down as a BT-Step unit and would receive 20 V.
- An unpowered unit's OUT port also reads like Rd, because its 4.7 kΩ pull-ups lead into a dead 3.3 V rail. An OUT-to-OUT cable would therefore put 20 V backwards across that unit's U7, right at its 21 V limit.
- This follows from the chosen design (20 V pass-through, OUT for BT-Step units only). It cannot be fixed in firmware alone.

For this revision: plug OUT only into another unit's IN, and label it. For v0.3: identify the downstream unit before applying 20 V, for example with a signature on the unused J2 data pins, and disconnect the pull-ups when unpowered.

### 5. VBUS_OUT has no clamp

- TI's TPS25947 datasheet (section 8.3.1 and layout guidelines) asks for a Schottky diode from OUT to ground, and for USB-C ports a TVS from OUT to IN. The board has neither.
- U7 cuts a short circuit off within 500 ns at about 6 A. The cable's inductance then drives OUT negative, and the pin's limit is -0.3 V.
- C25 is 1 µF, which is less at 20 V bias.

For v0.3: a Schottky and a TVS at J2, and 10 µF/50 V for C25 (already on the BOM as C3).

### 6. Motor braking energy has nowhere to go

- U6 blocks reverse current, so energy returned by a decelerating motor stays on VMOT. C10 absorbs about 5 mJ between 20 V and 24.4 V, then D2 conducts.
- D2 (SMBJ22A) starts conducting between 24.4 and 26.9 V. U6's output is recommended up to 23 V, with an absolute maximum of 28 V. Hard braking of a heavy load could approach that.
- The driver's overvoltage output (TMC_OV) goes only to the ESP32.

For this revision: limit deceleration in firmware and watch VMOT_SNS. For v0.3: a brake transistor and resistor driven by TMC_OV, or much more capacitance on VMOT.

## Minor, or for the next revision

- **Input current budget.** U6 allows 2.5 A and U7 3 A, so the board can ask J1 for more than a 3 A source gives. Firmware should read the source's current from the CH224Q and limit motor current and OUT accordingly.
- **PD chip pin names.** U4's CC1 and CC2 net names are swapped relative to the datasheet. Harmless, since USB-C plugs go in either way.

- **Bulk capacitance.** C10 is 47 µF. The TMC5240 datasheet recommends at least 100 µF at VS "for best performance". Acceptable for a 1.2 A motor; fit 100 µF if a part fits the footprint.
- **AUX input.** J4 reaches GPIO21 and the TMC5240 REFL pin through 1 kΩ with no clamp. It is a 3.3 V input only. Add a clamp and a small filter capacitor next revision.
- **LED.** Green and blue need 2.6 to 3.4 V forward on a 3.3 V rail, so they may be dim.
- **No test points.** Probing has to be done on component pads.

## Layout

No layout fault that stops the board working. The planes were checked by solving the current flow through the actual filled copper (0.5 oz inner layers):

| Path | Current assumed | Resistance | Loss |
|---|---|---|---|
| VMOT plane, U6 output to TMC5240 supply pins | 1.5 A | 4.3 mΩ | 10 mW |
| VBUS_IN plane, J1 to U7 input (chain current) | 3 A | 2.8 mΩ | 25 mW |
| VBUS_IN plane, J1 to U6 input | 1.5 A | 0.3 mΩ | under 1 mW |
| VBUS_OUT island, U7 output to J2 | 3 A | 2.0 mΩ | 18 mW |

Things worth tidying if the board is ever re-routed:

- **Signal tracks on the power layer.** The autorouter put four signals on In2 (AUX_IN, VMOT_EN, VMOT_FLTn, USB_DP). The AUX_IN track runs diagonally across the VMOT plane and forces the motor supply current through a gap of about 2.5 mm beside the bottom-left mounting hole. `docs/renders/vmot_plane_current.png` shows the flow. The resistance above includes this detour, so it is harmless electrically.
- **Vias.** U6 output, U7 input and U7 output each use two 0.3 mm vias. At 3 A chain current that is 1.5 A per via: adequate, with little margin. Add a third.
- **Track widths.** The buck switch node is 0.2 mm wide for 4.9 mm, and each motor output has 2 to 5 mm at 0.3 mm. Both carry their current, but 0.4 mm and 0.5 mm would be better.
- **Bulk capacitor and TVS diodes.** C10, D1 and D2 reach their planes through 0.35 mm tracks 3 to 6 mm long. Vias beside the pads would lower the inductance.

## What firmware must do

These follow from the hardware and are easy to miss.

1. Keep OUT_EN and VMOT_EN low at boot. Enable OUT only after a pull-down (Rd) is detected on an OUT CC line.
2. Hold SLEEPN low until VMOT is up, then wait 2.5 ms before talking to the driver.
3. Re-initialise the TMC5240 every time VMOT is switched on. Its logic runs from VS, so it has no SPI and loses its registers while VMOT is off.
4. Select the driver's 3 A current range. With R16 at 15 kΩ full scale is 2.4 A peak (1.7 A RMS); scale to about 71 % for 1.2 A RMS. The default range gives only 0.55 A RMS.
5. Enable internal pull-ups on TMC_OV, TMC_DIAG0, TMC_DIAG1, VMOT_FLTn, OUT_FLTn and PD_PGn. All six are open-drain and have no resistor on the board.
6. Read the PD source's voltage and current from the CH224Q before enabling VMOT or OUT, and stay inside that budget.
7. Limit deceleration so VMOT stays under 23 V, and treat a TMC_OV signal as a fault.
8. First flash: hold BOOT while plugging in USB.

Added 2026-11-30, found while writing the firmware (`firmware/README.md`):

9. Do not treat VMOT_FLTn or OUT_FLTn low as a fault by itself. The TPS259470 also pulls FLT low while it blocks reverse current (datasheet table 7-3): from the output being about 30 mV above the input until the input is about 100 mV above the output again. For U6 that is every time the motor brakes and lifts VMOT above VBUS. Count VMOT_FLTn as a fault only while VMOT is clearly below VBUS and the line stays low; OUT_FLTn has no voltage to compare against, so require it to stay low for some tens of milliseconds.
10. Drive OUT_EN, VMOT_EN and SLEEPN low and DRV_ENN high in the panic handler, in the task-watchdog interrupt and before every software restart. On the ESP32-S3 these reset the two CPUs only (ESP-IDF `esp_restart_noos`): the GPIO outputs keep their last level until the next boot sets them again, and a boot that never gets that far leaves them there. The pull resistors on the board (finding 1) act only when the pins are released, which happens on a power-on reset but not on these. This applies to any firmware flashed onto the board, test sketches included.

## Verified correct

- **ESP32-S3-MINI-1U.** Every used GPIO exists on the N8 module. Strapping pins are safe (GPIO0 on the BOOT button, GPIO45/46 unconnected with internal pull-downs). EN has 10 kΩ and 1 µF. USB is on GPIO19/20. All ADC nets are on ADC1.
- **TMC5240.** All pins match the datasheet. The charge-pump and VCP capacitors are right. Unused inputs are grounded. Motor connector pins 1-2 are one coil and 3-4 the other.
- **MT6701.** Matches the datasheet's SSI reference circuit (MODE tied to VDD, 0.1 µF, DO/CLK/CSN on pins 6/7/8). It sits on the board centre, over the shaft.
- **USBLC6.** Line pairing is correct, and its supply pin is on 3.3 V rather than VBUS.
- **CH224Q.** Pin numbers match the DFN-10 pinout. R1 at 120 kΩ requests 20 V. Both supply pins are tied to VBUS with 1 µF/50 V.
- **TPS62933 buck.** The feedback divider gives 3.33 V. Inductor, output capacitance, soft-start and bootstrap capacitors match the datasheet's design table. EN and RT may float.
- **TPS259470 eFuses.** Pin numbers match. Current limits are 2.5 A (U6) and 3.0 A (U7). Overvoltage lockout is 23.6 V rising. Start-up ramps are 6 and 9 V/ms. Both are held off at power-up, once finding 1 is fixed.
- **Voltage ratings.** Every capacitor on VBUS and VMOT is rated 35 V or 50 V. TVS and bulk capacitor polarity is right. The ADC dividers give 1.91 V at 21 V.
- **USB-C ports.** VBUS, ground, CC and data pins are on the right pads. The 4.7 kΩ pull-ups on J2 advertise 3 A.
- **Power-up glitches.** DRV_ENN glitches for 60 µs at power-up, which is harmless because the driver has no supply then.

## Not verified

- The motor cable's wire order. Check each coil pair with a multimeter before plugging a motor in.
- Whether the motor's rear shaft end takes the magnet at the planned 1.5 mm gap.
- ESP32 pin states in ROM download mode beyond what the reset table gives.
- How the CH224Q behaves in a chained unit, where it sees 20 V and no PD source. Its datasheet does not say. This is the main thing the first two boards will answer.
- Whether the CH224Q's unused DP/DM pins may float. The datasheet is silent; they only serve legacy fast-charge protocols.

## Before ordering, and at bring-up

At order time:

- **Confirm Parts Placement** and **Confirm Production File** are switched on in the saved order, so JLCPCB shows its placement and production files for approval before it builds. Answer within 48 hours (production file) and 72 hours (placement), or it proceeds automatically.
- Consider 2 assembled boards for the first run. About $140 of the price is fixed, so 5 costs only about $50 more, but a first run of a new design often needs a second.

Bring-up order, with a bench supply limited to 100 mA before any USB-C charger:

1. 5 V on VBUS with no firmware: check +3V3, and that OUT and VMOT stay at 0 V.
2. Flash over USB. Check the encoder reads with a magnet held over the board.
3. USB-C charger: check PD negotiates 20 V before VMOT_EN is ever raised.
4. Enable VMOT with no motor: check the driver answers on SPI.
5. Connect the motor at low current. Raise current in steps and watch the driver temperature.
6. Chain a second board last, IN to OUT only, and watch the downstream unit's VBUS and PD chip.
