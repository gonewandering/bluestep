# BT-Step

A self-contained NEMA 17 stepper with an ESP32-S3 (Wi-Fi + BLE), a TMC5240 driver and an MT6701 magnetic encoder, powered and daisy-chained over USB-C PD (20 V).

## Layout

| Path | What |
|---|---|
| `docs/spec.md` | System spec: decisions, block diagram, parts, power and chaining, stack-up, pin plan, risks |
| `docs/parts-list.md` | What to buy besides the board: motor plug, contacts, studs, standoffs, spacers |
| `hardware/bom.csv` | Preliminary BOM (LCSC numbers where known; many TBD) |
| `hardware/kicad/` | KiCad project (next) |
| `case/fusion/BTStepCase/` | Fusion script and the shared model description (`btstep_model.py`): stepper, board, rear cover, spacers, fasteners |
| `case/tools/` | Board-to-STEP export, headless fit check (FreeCAD), preview renderer |
| `case/ref/bt-step_pcb.step` | The assembled board as a 3D file, exported from KiCad |
| `case/exports/` | STL, STEP, Fusion archive and pictures written by the Fusion script; `check/` holds the headless check's report and previews |
| `firmware/` | PlatformIO project (ESP-IDF). Start with `firmware/README.md`: build, flash, commands, bring-up checklist |

## Rear cover and mechanical model (v0.2, first pass)

The whole unit is modelled: stepper, encoder magnet, spacers, board, rear cover, fasteners and motor cable, each as its own component. The board is the real one, imported from KiCad with its part models. Pictures: `case/exports/fusion_*.png`.

**The cover**

- **Size:** 42.3 mm square, flush with the motor's sides, so it adds no width. Its back face is 15.2 mm behind the motor (overall 55.2 mm without the shaft, against 40.0 for the bare motor).
- **What sets the height:** the 47 uF can C10 (5.8 mm) and the motor plug J3 (5.55 mm). Everything else on the board is 3.3 mm or lower, so a lower capacitor and connector on a later board would take about 2.5 mm off.
- **Openings:** USB-C IN (-X) and OUT (+X), motor plug and AUX plug (-Y), a window over the status LED, a pin-hole over the BOOT button, four vent slots over the driver.
- **USB-C openings:** each has two steps. The wall has a pocket, 12.7 x 6.8 mm, that the cable's overmold drops into. Behind it a collar inside the wall closes the opening down to the socket's metal shell with 0.25 mm of clearance. The overmold stops 0.3 mm in front of the socket, so the plug still seats fully. What is left open at each port is the socket itself, the 0.25 mm around it and the 0.25 mm between the board edge and the wall.
- **Corners:** solid. Each has a bore from the back face down to a 1.6 mm floor that sits on the board at its M3 hole; the fastener clamps that floor.

**Anchor points.** With `anchor='round'` (the default) the four motor through-bolts are replaced by M3 studs, 47.7 mm long, each ending in a round, internally threaded M3 standoff, 4.5 mm in diameter and 6 mm long (RAF M1003-3005-SS is one such part; check its listing). The standoff sits in the corner bore, surrounded by the print and flush with the back face. It leaves an open M3 thread facing backwards, 3 mm deep: four anchor points on the NEMA 17 31 mm square. `round_od` sets the bore for a different standoff diameter.

Two other styles are kept in the model: `anchor='hex'` uses M3 x 6 hex standoffs in cut-away corners where a spanner reaches them, and `anchor='screw'` uses plain M3 x 45 socket-head screws, with nothing to bolt onto.

**Building it**

1. In Fusion, open **Utilities > Add-Ins > Scripts and Add-Ins** (Shift+S), pick **BTStepCase** and press Run. If it isn't listed, add the folder `case/fusion/BTStepCase` with the **+** button.
2. A new design opens with the seven components. The script also writes the STL files, a STEP and `.f3d` of the assembly, pictures and `fusion_build.log` to `case/exports/`.

All dimensions are in the `P` dict at the top of `case/fusion/BTStepCase/btstep_model.py`. Edit and run again; the bodies are generated, so changes made by hand in Fusion are not carried over. Each run replaces the tab from the previous run unless you saved it under a name.

To check a change without Fusion (overlaps, tightest gaps, preview pictures):

```bash
/Applications/FreeCAD.app/Contents/Resources/bin/freecadcmd case/tools/check_model.py
```

```bash
python3 case/tools/preview.py
```

After a board change, re-export its 3D file with KiCad's Python (the board file itself is not modified):

```bash
/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/3.9/bin/python3 case/tools/export_pcb_step.py
```

That script also corrects five 3D models that sit offset from their footprints in `hardware/kicad/lib` (both USB-C sockets, J3, J4, U3) and leaves out C10, whose library model is the taller 7.7 mm can. The footprints and the board are right; only the models used for KiCad's 3D view are off.

**Printing.** ASA or PETG, not PLA; the motor runs hot enough to soften it. Print the cover with its back face on the bed; with the solid corners it needs no supports. Walls are 0.9 mm (two 0.45 mm lines), the lid 1.2 mm. The spacers can be printed or replaced by 6 mm M3 spacers of 6 mm outside diameter.

**Motor cable.** The motor has a 6-pin socket on its side, and the board's motor socket faces out of the same side, 17 mm further back. The cable between them is a PHR-6 plug, a PHR-4 plug and four leads, and because both plugs point outwards the leads make a loop beside the motor. With JST's ready-made 51 mm leads the loop stands about 15 mm off the motor's side. Leads crimped to 33 mm, the shortest that still make the bend, bring that to about 6 mm. The 51 mm leads are the chosen option; `cable['lead_len']` sets the length in the model. The board and cover can be turned in quarter turns on the motor, so the plug side can face whichever side the motor's socket is on.

**Parts to buy.** `docs/parts-list.md` lists the motor plug and the fasteners with quantities and part numbers.

**Fitting the studs.** A round standoff has no flats to turn it by, so fix each one to its stud with thread-locker and treat the pair as one long bolt. To drive it, run an M3 screw with a nut into the standoff's open thread, lock the nut down against the standoff, and turn the screw; take them out afterwards. Tighten snug, not hard: the standoff bears on 6.8 mm2 of plastic. Swap the motor's through-bolts one corner at a time so the end caps stay aligned, and do not pull the rotor out. This procedure has not been tried yet.

**Not checked yet**

- The motor's 6-pin socket is modelled where such sockets usually sit: centred on one side, 4 mm below the rear face, standing 1 mm proud. Measure yours and set `socket` in the model.
- The motor dimensions are typical 17HS4401 values, not measured: body length, corner chamfer, where the socket sits, whether the rear shaft end is reachable for the magnet, and the thread depth in the front flange.
- Nothing has been printed. The tightest fits are 0.25 mm: around the board, around each USB-C socket and beside the AUX socket.
- Dust: the USB-C ports are closed up as far as a printed part allows, but the vent slots, the LED window, the button pin-hole and the two plug windows are still open.
- The FPC antenna has no mount yet; it would sit under the lid, 6.4 mm above the board.

## PCB (v0.2, routed)

Status: **placed, routed and DRC-clean** (0 unconnected, 0 errors, schematic parity clean). Not yet reviewed by a person or fabricated.

Design review of 2026-11-24: `docs/design-review.md`. Its three value fixes (R32, R21, C12) are applied, bottom-side rotations in the placement file are corrected for JLCPCB, and the fab files are re-exported; the copper is unchanged. JLCPCB's placement preview was checked on both sides. Fab files exported before that date must not be ordered. The OUT port is experimental on this revision: it has no clamp diodes and cannot tell a BT-Step unit from another USB-C device.

| File | What |
|---|---|
| `hardware/kicad/bt-step.kicad_pro` / `.kicad_sch` / `.kicad_pcb` | KiCad 10 project. Open the `.kicad_pro` |
| `hardware/kicad/bt-step_schematic.pdf` | Schematic |
| `docs/renders/` | 3D renders (top, bottom, angled) and `copper_layers.pdf` |
| `hardware/kicad/fab/bt-step_gerbers.zip` | Gerbers + drill files for JLCPCB |
| `hardware/kicad/fab/bt-step_bom_jlc.csv`, `bt-step_cpl_jlc.csv` | JLCPCB assembly BOM and pick-and-place |

Stack-up: F.Cu signals + parts / In1 GND plane / In2 power (VBUS_IN north, VMOT south, VBUS_OUT island under J2) / B.Cu signals + parts.

### How the board is built

Everything is generated, so change the scripts rather than hand-editing the board. `$KPY` is KiCad's bundled Python:
`/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/3.9/bin/python3`

| Script (`hardware/kicad/gen/`) | Job |
|---|---|
| `gen_schematic.py` | Netlist in Python. Writes the schematic and `netlist.json` (run with `.venv/bin/python`) |
| `placement.py` | Hand-planned position of every part, plus the scripted copper: fan-out vias, the two TMC5240 buses, motor outputs, USB, CC lines, power taps |
| `gen_board.py` | Builds the board from `netlist.json` + `placement.py` and reports overlaps |
| `route_board.py` | Planes, Specctra export/import, dangling-copper cleanup, GND stitching, parity bookkeeping |
| `pipeline.sh` | Runs the whole sequence, with Freerouting for the remaining short connections |
| `maze_route.py` | Small A* router for any last pad-to-pad connection: `$KPY gen/maze_route.py R10.1:U6.5` |
| `route_board.py sync` | After a value-only change in `gen_schematic.py`: copies values, LCSC numbers and the not-fitted flag onto the routed board without touching copper |
| `export_fab.py` | Gerbers, drills, JLC BOM and CPL |

```bash
hardware/kicad/gen/pipeline.sh 60 1
```

The autorouter's result varies from run to run. After a run, check `kicad-cli pcb drc`; if a connection or two is left, use `maze_route.py`.
The committed board came from one such run plus one maze-routed connection (R10 to U6) and one ground via.

Freerouting 2.5.0 (`tools/freerouting/`, checksum-verified from GitHub releases) runs on OpenJDK 25 (`brew install openjdk@25`).

## Phases

1. ~~Architecture and part selection~~ (draft in `docs/spec.md`)
2. Case: rear cover and full mechanical model, first pass (not printed)
3. ~~Schematic (KiCad), then 4-layer layout~~ (v0.2 routed, DRC-clean; needs a human review)
4. JLCPCB fab + assembly
5. Firmware (PlatformIO): v0.1 in `firmware/` builds and is unit-tested on the host; not yet run on a board
6. Print, assemble, bench test (thermal, RSSI, chain power)
