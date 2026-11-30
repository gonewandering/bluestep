# BT-Step battery variant (v0.2-bat)

The BT-Step board with a battery charger, a battery connector and a four-LED level gauge added. It still charges over USB-C, still has the USB-C OUT chain port, and runs from the pack with no cable attached (Wi-Fi or Bluetooth as before).

This folder is a self-contained copy: generators, part libraries and KiCad project. Nothing in `hardware/kicad/` was changed.

**Status (2026-11-25): not finished. Do not order this board.**

- Schematic: done. ERC shows 0 violations, and the board matches it (schematic parity clean).
- Placement: done. All 106 parts are placed with no courtyard overlaps.
- Charger power stage (inductor, PMID, SYS, BAT and ground paths): routed by script. DRC shows no clearance or short errors.
- Routing: **16 connections are still open** after the autorouter and two rounds of the maze router. They are listed under "Open connections" below.
- DRC warnings besides those: two dangling vias, two pairs of same-net vias drilled too close together, and the six silkscreen warnings the base board also has.
- No fab files have been exported, and nobody has reviewed the design.

## Files

| File | What |
|---|---|
| `bt-step-battery.kicad_pro` / `.kicad_sch` / `.kicad_pcb` | KiCad 10 project. Open the `.kicad_pro` |
| `gen/` | Generators, copied from `hardware/kicad/gen/` and extended. Battery-specific code is marked "battery variant" |
| `lib/` | Part libraries, copied from `hardware/kicad/lib/`, plus the five new parts |
| `gen/preview.sh`, `gen/zoom.sh`, `gen/check.sh`, `gen/prep_check.sh`, `gen/dump_board.py` | New helpers: placement plots, zoomed layer plots, ERC + DRC summary, DRC of the unrouted board, board geometry as text |
| `gen/strip_inner.py`, `gen/ripnet.py` | New helpers: remove routed tracks from the inner layers, or of named nets |
| `erc.json`, `drc.json` | Last reports written by `gen/check.sh` |

## How power flows

```
 USB-C IN ── VBUS_IN (5 V → 20 V, CH224Q as before) ──┬─► U7 eFuse ─► USB-C OUT (chain, unchanged)
                                                       └─► U9 BQ25798 buck-boost charger + power path
                                                                │ SYS
                                         VSYS ◄────────────────┤
                                          ├─► U5 3V3 buck ─► +3V3 (ESP32, encoder, logic)
                                          └─► U6 eFuse ─► VMOT ─► TMC5240 ─► motor
                                                                │ BAT
                                         Q1 ship FET ◄──────────┘
                                          └─► J5 battery connector (2 to 4 cells in series)
```

- On USB the charger feeds VSYS and charges the pack. With USB removed the pack feeds VSYS through the charger's internal FET. With no pack fitted the board still runs from USB.
- **VMOT is now pack voltage, not 20 V**: 9.0 to 12.6 V for three cells, 12.0 to 16.8 V for four. Top speed under load falls roughly in proportion. This is an estimate, not a measurement.
- U6 still blocks reverse current, so braking energy stays on VMOT and off the charger (SYS is rated 23 V absolute maximum).

## What changed from the base board

| Item | Base board | Battery variant |
|---|---|---|
| U5 (3V3 buck) and U6 (motor eFuse) supply | VBUS_IN | VSYS |
| U6 and its five passives | Bottom west, on the VBUS_IN / VMOT plane split | Bottom south-west, beside the charger's SYS output |
| D2 (VMOT TVS) | Bottom south-west | Bottom east |
| R14, R15, C11 (VMOT sense divider) | Bottom west | Same area, moved about 3 mm north |
| C16 to C19 (driver supply caps) | y = 9.4 | 0.6 mm east, 0.4 mm north |
| C10 (47 µF) | (-7.5, 6.2) | 0.8 mm north, clear of J5's pads |
| J3 (motor) | x = 1.5 | x = 3.2. **The case opening moves 1.7 mm** |
| J4 (AUX) with R23, R24 | South edge, west of J3 | East edge, south of USB-C OUT. **New case opening** |
| J5 (battery) | none | South edge, where J4 was. **New case opening** |
| SW1 | To GPIO0 | To the charger's QON pin, and to GPIO0 through D3 |
| R21 (not fitted on the base board) | Pads present | Left out |
| J3 solder tabs | Not connected | Grounded |
| In2 plane | VBUS_IN north, VMOT south, VBUS_OUT island | Adds a VBUS_IN strip down the west edge and along the south edge to the charger, and a ground island under the charger |
| Schematic sheet | A2 | A1 (battery block added below) |

Coordinates are mm from the board centre, as in `gen/placement.py`.

## Parts added

JLCPCB stock read on 2026-11-25; check again before ordering.

| Ref | Part | LCSC | JLC stock | Notes |
|---|---|---|---|---|
| U9 | TI BQ25798RQMR, QFN-29 4 × 4 | C2876593 | 6,818 (Extended) | 1 to 4 cell buck-boost charger, power path, 16-bit ADC, I²C address 0x6B |
| L2 | Sunlord WPN4020H1R0MT, 1 µH | C98359 | 2,724 (Extended) | 26 mΩ, 5.8 A rated, 8.7 A saturation. Same footprint as L1 |
| Q1 | AO3400A, SOT-23 | C20917 | Basic | Ship FET between pack and charger |
| D3 | BAT54WS-7-F, SOD-323 | C124205 | 62,351 (Extended) | Keeps the QON pull-up out of the ESP32 while +3V3 is off |
| J5 | JST S2B-PH-SM4-TB | C295747 | 13,515 (Extended) | 2 A. Pin 1 (west) = pack −, pin 2 (east) = pack + |
| LED2 to LED5 | LTST-C190KGKT, 0603 yellow-green | C125094 | 382,091 (Extended) | 25 / 50 / 75 / 100 %. 2.0 V forward, so 3.3 V drive works |
| RT1 | Murata NCP15XH103F03RC, 10 kΩ NTC | C77131 | 303,842 (Extended) | Beside the divider R53 / R54 |
| C30, C33 to C35 | 10 µF 50 V 0805 | C440198 | Basic | VBUS and PMID |
| C37 to C39 | 22 µF 25 V 0805 | C45783 | Basic | SYS and BAT |
| C31, C32, C36 | 100 nF 50 V 0402 | C307331 | Basic | At the VBUS, PMID and SYS pins |
| C40 | 4.7 µF 16 V 0603 | C19666 | Basic | REGN |
| C41, C42 | 47 nF 50 V 0402 | C272875 | Extended | Bootstrap |
| R50 | 10.5 kΩ 1 % | C25850 | Extended | Cell count: see below |
| R53, R54 | 5.23 kΩ, 30.1 kΩ 1 % | C25907, C29402 | Extended | Thermistor network from the datasheet |
| R51, R52, R55 to R58, R60 to R63 | 120 k, 100 k, 100 Ω, 10 k, 1 k | already on the BOM | | |

## Battery pack

- **2, 3 or 4 Li-ion or LiPo cells in series.** R50 sets the count the charger assumes at power-up, and with it the charge voltage: 6.04 kΩ = 2 cells (8.4 V), **10.5 kΩ = 3 cells (12.6 V, fitted)**, 17.4 kΩ = 4 cells (16.8 V). A wrong value overcharges or undercharges the pack.
- **The pack must have its own protection board** with over-voltage, under-voltage and short-circuit cut-off and cell balancing. The board has none of these per cell.
- **Check polarity before plugging in.** J5 pin 2 (east, nearer the motor connector) is pack +. JST-PH packs are wired both ways round, and the board has no reverse-polarity protection.
- J5 is rated 2 A. The default charge current is 1 A.
- Runtime, from the power budget in `docs/spec.md` and not measured: a 3-cell 1000 mAh pack gives about 1.25 h of continuous moving or 4.5 h of holding.

## ESP32 pins added

| GPIO (module pin) | Signal | Notes |
|---|---|---|
| 6 (10) | CHG_SDA | Charger I²C, own bus, 10 kΩ pull-up to +3V3 |
| 7 (11) | CHG_SCL | |
| 8 (12) | CHG_INTn | Open drain, 10 kΩ pull-up. Can wake the ESP32 from deep sleep |
| 35 (31) | BAT_LED1 (25 %) | Active high, 1 kΩ, LED to ground |
| 43 = TXD0 (39) | BAT_LED2 (50 %) | Flickers during the ROM boot log |
| 45 (41) | BAT_LED3 (75 %) | Strapping pin: the LED to ground keeps it low at reset |
| 46 (44) | BAT_LED4 (100 %) | Strapping pin: same |

GPIO0 still reads the button, now through D3: pressed is about 0.3 V. GPIO14 is the only spare left.

## What firmware must do

The firmware in `firmware/` does not know about this variant yet.

1. Talk to the charger on its own I²C bus (GPIO6/7, address 0x6B). The CH224Q stays on the old bus; it is unpowered on battery.
2. Reset the charger's watchdog or switch it off, or the charger falls back to its defaults (1 A charge, cell count from R50).
3. Lift the input-current clamp once the source is known. R51 / R52 hold it at about 1.5 to 1.6 A until firmware clears EN_EXTILIM and sets IINDPM from the PD contract, minus whatever the chain port is passing on.
4. Never enable OTG mode. It would drive VBUS_IN, and with it both USB-C ports, from the battery.
5. Enable VMOT whenever VSYS is up; it no longer waits for 20 V on VBUS. Re-initialise the TMC5240 each time, as before.
6. Scale motion limits to the pack voltage.
7. Read VBAT and IBAT from the charger's ADC and drive the four LEDs. A button press should show the level; chase the LEDs while charging.
8. At low battery stop the motor, then put the charger in ship mode. Q1 then disconnects the pack. Plugging in USB or holding SW1 for about a second reconnects it.
9. RT1 measures the board beside the charger, not the pack. If the pack sits away from the motor, set TS_IGNORE or widen the thresholds.
10. The encoder stays powered whenever +3V3 is up, so deep sleep is not a storage state. Use ship mode for storage.

## Building it

`$KPY` is `/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/3.9/bin/python3`.

```bash
.venv/bin/python hardware/kicad-battery/gen/gen_schematic.py
```

```bash
hardware/kicad-battery/gen/pipeline.sh 60 1
```

```bash
hardware/kicad-battery/gen/check.sh
```

`gen/preview.sh OUTDIR [REF ...]` rebuilds the unrouted board, lists placement warnings and pad positions, and plots both sides. `gen/export_fab.py` writes the JLCPCB files to `fab/`; it has not been run for this variant.

## Open connections

From `gen/check.sh` on 2026-11-25. Each one is a net the board does not yet connect.

| Net | Missing link | What it breaks |
|---|---|---|
| VSYS | Charger output to the 3V3 buck (C4, U5) | **No +3V3: the board does not run** |
| CHG_SCL | U9 pin 14 to R57 / ESP32 | No charger I²C |
| CHG_INTn | U9 pin 21 to R58 / ESP32 | No charger interrupt |
| CHG_QON | SW1 to D3 and to U9 pin 12 | Button does not reach GPIO0 or the charger |
| BTN_BOOT | D3 to ESP32 GPIO0 | No BOOT button, so no first flash |
| CHG_PROG | U9 pin 20 to R50 | Cell count undefined |
| CHG_TS | U9 pin 16 to the thermistor network | Charging blocked or unprotected |
| CHG_BTST1 | U9 pin 4 to C41 | Buck-side gate drive does not work |
| CHG_SW2 | C42 to the SW2 node | Boost-side gate drive does not work |
| VBAT_PACK | R55 to pack + | Battery voltage sense missing |
| VMOT_FLTn | U6 pin 4 to ESP32 | No eFuse fault signal |
| VMOT_OVLO | R10 to R11 / U6 pin 2 | eFuse over-voltage pin floats |
| VBUS_IN | R5 (sense divider) to the rail | VBUS_SNS reads zero |
| GND | U6 pin 8 to the bottom ground pour | eFuse ground open |
| GND | A piece of the top ground pour to the bottom pour | Isolated copper |

(CHG_QON counts twice in DRC, which makes 16.)

**Why they are open.** U9's signal pins are fenced in: the BAT path to Q1 runs along their north-east side, the row C42 / R55 / R50 / R52 sits 0.6 mm north of them, and J5's pads on the other side of the board block vias. The routers leave whichever nets they route last with no way out. The VSYS feed to the 3V3 buck has to cross the whole board and was only ever routed through the inner plane, which cut the motor supply plane in two; those inner-layer tracks were removed again.

**What it needs.** Not more router passes. In `gen/placement.py`:

1. Script the escape of every U9 signal pin to a via or to its part, as the base board does for the ESP32 and the TMC5240.
2. Move C42, R55, R50 and R52 about 0.8 mm north, or move Q1, so the north-side pins have room to fan out.
3. Plan the VSYS feed to U5, for example as its own In2 strip up the east edge and along the north edge.
4. Reserve a channel down the west edge for SCL, SDA, INT and QON.

Then run `gen/prep_check.sh`, `gen/pipeline.sh`, `gen/strip_inner.py` and `gen/maze_route.py` for whatever is left. `gen/ripnet.py` removes the routing of named nets so they can be redone in a better order.

## Changes to the routing scripts

- `route_board.py` and `maze_route.py` now exit without Python's normal shutdown, and keep removed board items referenced. KiCad 10.0.8 otherwise crashed (segmentation fault) in the clean-up and second-pass steps.
- `maze_route.py` keeps to the outer layers unless `MAZE_INNER=1` is set; `MAZE_W` and `MAZE_VIA` set track and via size.
- `pipeline.sh` takes `RESUME=1` to continue from a board whose first pass is already imported.
- The charger footprint from EasyEDA had four corner pads KiCad rejects (the pad's anchor lay outside its copper). They were redrawn to the same outline from TI's land pattern, with 0.2 mm legs.

## Not verified

- **Nobody has reviewed this.** The BQ25798 pin table, application circuit, cell-count table and footprint were read from TI's datasheet (SLUSDV2C, June 2026). The other new parts were not checked pin by pin against their datasheets.
- **LED and diode polarity** come from the EasyEDA library parts. Check them in JLCPCB's placement preview.
- **Ship FET drive.** The charger drives Q1's gate with about 100 nA. Q1's gate leakage has to stay well below that, also when warm; this was not checked against the AO3400A datasheet.
- **Button hold time.** Holding SW1 long enough makes the charger power-cycle the system (its QON reset function). The time was not looked up.
- **Heat.** The charger adds dissipation inside a closed cap beside a warm motor. Not estimated.
- **Motor performance at pack voltage.** The speed estimate is a proportion, not a measurement.
- **Four-cell packs.** The BAT pin is rated 20 V absolute maximum against a 16.8 V charge voltage. TI suggests a clamp diode when such a pack is hot-plugged on long leads; none is fitted.
- **No reverse-polarity protection** on J5.
- **Plane resistance** on the new In2 split was not calculated.
- **Case.** Three openings move or are new, J5 is 5.5 mm tall like J3, and there is no battery housing yet.
- **Firmware** has not been changed.
- Everything listed as not verified for the base board in `docs/design-review.md` still applies.
