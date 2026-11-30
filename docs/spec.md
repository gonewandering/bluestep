# BT-Step — system spec (v0.2 draft)

A self-contained NEMA 17 stepper: motor, driver, encoder and ESP32 radio in one unit,
controlled over Wi-Fi or Bluetooth LE, powered and daisy-chained over USB-C.

Status: **schematic and 4-layer PCB done (v0.2)**: routed, DRC-clean, fab files exported. It has not been reviewed by a person or built yet. Files and scripts are listed in the README.

---

## 1. Decisions so far

| Topic | Decision | Why |
|---|---|---|
| Motor | NEMA 17, 40 mm, 17HS4401 class (1.7 A, 1.5 Ω, 2.8 mH, 40–43 Ncm) | Common size; good torque/heat balance at 20 V |
| Supply | USB-C PD, 20 V requested by a CH224Q | Highest fixed PDO every 60 W+ charger offers. The CH224Q tolerates 32 V on its CC/VBUS pins and has I²C status |
| Chaining | IN (PD sink) + OUT (20 V pass-through via eFuse, BT-Step units only) | Cheap and compact; one charger feeds the chain |
| Feedback | MT6701 magnetic encoder, 14-bit over SSI, read by the ESP32 | The SOP-8 MT6701 can't output SSI and ABZ at the same time, so the TMC5240 encoder input is unused |
| MCU | ESP32-S3-MINI-1U-N8 (Wi-Fi 4 + BLE 5, native USB) | Small; the external antenna keeps RF away from the steel motor |
| Driver | TMC5240 (36 V, ~2 A RMS, hardware ramp generator) | Motion runs in silicon, so Wi-Fi can't disturb step timing. **In JLCPCB stock**, so no pre-order is needed |
| Power switching | 2 × TPS259470 eFuse (VMOT and OUT) | Soft-start, current limit, OVLO, reverse blocking, fault flag, 2 × 2 mm |
| PCB tool | KiCad 10 | |
| Case tool | Autodesk Fusion | Generator script in `case/fusion/BTStepCase` |

## 2. Block diagram

```
 USB-C IN ──CC──► CH224Q (PD sink, CFG1=120k → 20 V) ──I²C + PG──► ESP32
    │ D+/D− ──USBLC6──► ESP32-S3 native USB (flash / debug / serial)
    │ VBUS_IN (5 V → 20 V)
    ├─► SMBJ22A ─┬─► TPS62933 buck (500 kHz) ─► +3V3 ─► ESP32, MT6701, TMC5240 VCC_IO, LED
    │            ├─► TPS259470 #1 (2.5 A, OVLO 23.6 V, EN from ESP32) ─► VMOT
    │            │        └─► 47 µF polymer + ceramics + SMBJ22A ─► TMC5240 VS ─► motor (JST-PH 4P)
    │            └─► TPS259470 #2 (3 A, OVLO 23.6 V, EN from ESP32) ─► VBUS_OUT ─► USB-C OUT
    │                                                         OUT CC1/CC2: Rp 4k7 (3 A) + ADC sense
    ESP32 ◄─SPI─► TMC5240 (ramp generator, StallGuard, DIAG0/1, OV, REFL = AUX endstop)
    ESP32 ◄─SSI─► MT6701 (own pins: CLK/DO/CSN; underside of PCB over the Ø8 mm magnet)
    ESP32 ──► RGB LED (common anode, 3 GPIOs) · BOOT/pair button · u.FL → FPC antenna in lid
```

## 3. Parts (as in the schematic)

Stock was read from JLCPCB/LCSC on 2026-11-23; check again before ordering. JLC = Extended unless noted.

| Ref | Part | LCSC | Package | Notes |
|---|---|---|---|---|
| U1 | ESP32-S3-MINI-1U-N8 | C2980299 | 15.4 × 15.4 × 2.4 | 8 MB flash, no PSRAM, u.FL |
| U2 | TMC5240ATJ+T | C7494373 | TQFN-32 5 × 5 | JLC stock 2532 |
| U3 | MT6701CT-STD-R | C3003196 | SOP-8 | Reel part number; the tube version (C5451785) is out of stock |
| U4 | CH224Q | C46061833 | DFN-10 2 × 2 | Same pin functions as the CH224A. The CH224K (C970725) is out of stock |
| U5 | TPS62933DRLR | C3200405 | SOT-583 | 31.6 k / 10 k FB, 4.7 µH, 2 × 22 µF |
| U6, U7 | TPS259470ARPWR | C3662799 | VQFN-HR-10 2 × 2 | 2.7–23 V operating, **28 V abs max**. R_ILM = 3334 / I |
| U8 | USBLC6-2SC6 | C7519 | SOT-23-6 | VBUS pin to +3V3 (rated 6 V max) |
| L1 | Sunlord WPN4020H4R7MT | C98363 | 4 × 4 × 2 | 4.7 µH, Isat 4 A |
| D1, D2 | SMBJ22A (Littelfuse) | C224015 | SMB | VBUS_IN and VMOT |
| C10 | Panasonic EEH-ZA1V470P | C178639 | Ø6.3 × 5.8 (6.1 max) | 47 µF 35 V hybrid polymer |
| J1, J2 | HRO TYPE-C-31-M-12 | C165948 | top-mount, 3.26 mm tall | Shell has 4 THT legs |
| J3 | JST S4B-PH-SM4-K-TB | C265332 | 11.9 × 8.6 × 5.5 | Motor. Large footprint, so it goes at the −Y edge |
| J4 | JST SM03B-SRSS-TB | C160403 | 5 × 4.3 × 2.9 | AUX: +3V3 / signal / GND |
| LED1 | XL-1615RGBC-RF | C965840 | 1.6 × 1.5 | Common anode; R 470 Ω, G/B 100 Ω |
| SW1 | TS-1088-AR02016 | C720477 | 3.9 × 3.0 × 2.0 | **JLC Basic** |
| AE1 | 2.4 GHz FPC antenna, u.FL | — | adhesive | Bought separately; stuck inside the lid |
| M1 | Diametric NdFeB magnet Ø8 × 2.5 mm | — | — | MT6701 recommended size; air gap ≤ 2.0 mm |

Passives (0402 unless noted) are listed in `hardware/kicad/bom_generated.csv`. LCSC numbers for them get matched at order time.

## 4. Power and chaining

**Head unit.** The charger attaches and supplies 5 V. The CH224Q negotiates 20 V and pulls PG low.
The ESP32 boots on 5 V and enables VMOT (U6) only once VBUS_SNS reads ≥ 18 V.
On a 5 V-only charger, the radio works but the motor stays off.
The ESP32 can read the charger's offered current over I²C (CH224Q register 0x50, 50 mA units) and budget the chain.

**Chained units.** The upstream OUT port presents Rp 4.7 kΩ to 3.3 V on both CC pins, which advertises 3 A.
Firmware watches OUT_CC1/2_SNS. When one reads about 1.7 V (a downstream Rd), it enables U7.
U7 ramps VBUS_OUT at about 9 V/ms (220 pF on dVdt) with a 3 A limit.
The downstream CH224Q finds no PD source. Its PG stays high, and its firmware relies on VBUS_SNS instead.

**Safety.**
- OUT gives 20 V to any sink: BT-Step units only. Label the port, and keep OUT disabled until it's enabled from the app.
- Plugging a charger into OUT is harmless, since both ends present Rp.
- Both eFuses lock out above 23.6 V (OVLO 187 k / 10 k).
- The 22 k resistor (R41) discharges VBUS_OUT after U7 turns off.

**Regen.** U6 blocks reverse current, so deceleration energy stays on VMOT.
The 47 µF cap and the SMBJ22A absorb it: breakdown starts at 24.4 V, well under the TMC5240's 36 V and the eFuse's 28 V.

## 5. Power budget (estimates)

Motor run current is 1.2 A RMS (70 % of rating). Hot winding resistance is taken as ~1.85 Ω.

| State | Motor copper | Driver | Logic + radio | Mech. out | Input @ 20 V |
|---|---|---|---|---|---|
| Idle, holding at 50 % | 1.3 W | ~0.3 W | 0.6 W | 0 | ~2.2 W / 0.11 A |
| Moving, light load | 5.3 W | ~1 W | 0.6 W | ~1–2 W | ~8 W / 0.4 A |
| Worst case | 5.3 W | ~1 W | 1.9 W peak | ~5 W | ~13 W / 0.65 A |

**Chain budget:** 60 W per chain (20 V × 3 A, any C-to-C cable). That's about 4 units at simultaneous worst case, or 6–8 at typical duty.

## 6. Mechanical stack-up (from motor rear face, +Z)

From the model in `case/fusion/BTStepCase/btstep_model.py`.

| z (mm) | Item |
|---|---|
| 0 | Motor rear face; 4 x M3 through-bolts on 31 mm pitch, replaced by studs |
| 0.5 to 3.0 | 8 x 2.5 mm magnet on the rear shaft end |
| 0 to 6.0 | Spacers, 6 mm outside diameter |
| 6.0 to 7.6 | PCB (4-layer, 40 x 40, chamfered); MT6701 on the underside, 1.5 mm air gap to the magnet |
| 7.6 to 13.7 | Components (tallest: EEH-ZA can 5.8 mm, 6.1 max; JST-PH 5.55 mm; USB-C 3.3 mm) |
| 7.6 to 9.2 | Cover floor under each standoff, clamping the board at the four holes |
| 14.0 to 15.2 | Cover lid |
| 9.2 to 15.2 | Round M3 standoffs, 4.5 x 6 mm, on the studs, flush with the lid: the four rear anchor threads |

The cover is 42.3 mm square, flush with the motor's sides.


## 7. ESP32-S3 pin map (as wired, PCB v0.2)

Pins were chosen so each signal leaves the module on the side nearest its chip. SPI runs through the GPIO matrix, which is fine at the TMC5240's speeds.

| GPIO (module pin) | Signal | GPIO (module pin) | Signal |
|---|---|---|---|
| 0 (4) | BTN_BOOT (SW1; internal pull-up) | 21 (25) | AUX_IN (also TMC5240 REFL) |
| 1 (5) | VBUS_SNS (ADC1_CH0) | 26 (26) | SPI MISO |
| 2 (6) | VMOT_SNS (ADC1_CH1) | 47 (27) | SPI MOSI |
| 4 (8) | OUT_CC1_SNS (ADC1_CH3) | 33 (28) | SPI SCK |
| 5 (9) | OUT_CC2_SNS (ADC1_CH4) | 34 (29) | TMC_CSN (no pull-up: drive high at boot) |
| 9 (13) | I²C SDA (CH224Q) | 48 (30) | TMC_SLEEPN (internal pull-down; R21 pull-up not fitted) |
| 10 (14) | I²C SCL (CH224Q) | 36 (32) | ENC_CSN |
| 11 (15) | PD_PGn (internal pull-up) | 37 (33) | ENC_CLK |
| 12 (16) | VMOT_EN (100 k pull-down) | 38 (34) | ENC_DO |
| 13 (17) | VMOT_FLTn (internal pull-up) | 39 (35) | OUT_EN (4.7 k pull-down; GPIO39 pulls up at reset) |
| 15 (19) | TMC_OV (internal pull-up) | 40 / 41 / 42 (36–38) | LED R / G / B (active low) |
| 16 (20) | TMC_DIAG1 (internal pull-up) | 44 = RXD0 (40) | OUT_FLTn (internal pull-up) |
| 17 (21) | TMC_DIAG0 (internal pull-up) | 19 / 20 (23 / 24) | USB D− / D+ |
| 18 (22) | TMC_DRV_ENN (10 k pull-up) | | |

Spare: GPIO 6, 7, 8, 14, 35. Left unconnected: 3, 45, 46 (strapping) and 43 (TXD0, boot log).

### Changes made during layout

- **I²C pull-ups removed (R2, R3).** The CH224Q has ~10 kΩ pull-ups on SCL/SDA (datasheet R_PUFB). Run the bus at 100 kHz.
- **TMC_CSN pull-up removed (R22).** Firmware must drive CSN high before using SPI. DRV_ENN keeps its pull-up, so the driver stays off through reset.
- **Eight other pull-ups removed earlier** (PG, both FLT, DIAG0/1, OV, ENC_CSN, BOOT): use the ESP32's internal pull-ups.
- **CH224Q CC1/CC2 inputs swapped** relative to the connector pads. They are interchangeable.
- **Motor connector J3 pin order** is B1, B2, A2, A1 to match the driver pins. If the motor turns the wrong way, set the driver's shaft bit.
- **Via-in-pad** (unfilled, 0.3 mm) under the ESP32 ground pads and the TMC5240 thermal pad.

## 8. Firmware outline (later phase)

- PlatformIO + Arduino-ESP32 or ESP-IDF.
- Motion: write ramp parameters and targets to the TMC5240. Compare MT6701 angle to XACTUAL and correct deviations. StallGuard handles sensorless homing; REFL handles a hardware endstop.
- Control: BLE GATT (provisioning, local control), Wi-Fi with HTTP/WebSocket + mDNS, ESP-NOW for synchronised multi-axis moves.
- Power manager: PD status over I²C, VBUS/VMOT ADC, OUT port attach detection and gating, TMC5240 temperature derating.
- OTA updates.

## 9. Open items / risks

1. **eFuse 28 V abs max vs TVS clamp.** The SMBJ22A clamps at 35.5 V under its full rated surge. Real USB-C events are far smaller, but a 30 V-rated eFuse would add margin. The Littelfuse LS2406ERQ23 qualifies but has low stock.
2. **TMC5240 IREF 15 k.** I assumed the TMC2240-family K_IFS constants. Confirm against the TMC5240 datasheet, which wasn't retrievable here; only the eval-board schematic was.
3. **CH224Q in a chain.** Check what it does with VBUS present but no PD messages (it shouldn't matter, but verify on the bench).
4. **Motor**: rear shaft access for the magnet; whether the rear screws are M3 through-bolts and how long; connector position.
5. **Thermal** at 1.2 A in a closed ASA cap. Bench test with the TMC5240 temperature readout.
6. **Antenna**: check RSSI with the FPC antenna in the lid.
7. **Board area.** 40 × 40 mm with a JST-PH (102 mm²), two USB-C ports and a Ø6.3 cap is tight. Placement comes next.
