# Parts list: motor connector and fasteners

What one BT-Step unit needs besides the assembled board and the printed cover, to plug the motor in and bolt the unit together. Quantities are per unit and for the 5 boards on order.

Written 2026-11-24 for the model as it stands (`anchor='round'` in `case/fusion/BTStepCase/btstep_model.py`). Nothing here has been bought or tried on a real motor. Part numbers were checked against the listings named under Sources; prices and stock were not.

## 1. Motor connector

The motor has a 6-pin socket on its body, not loose leads (the owner's answer, 2026-11-24). So the motor cable is a short jumper with a plug on each end.

- **Board end:** the motor socket J3 is a JST S4B-PH-SM4-TB: PH series, 2.0 mm pitch, 4 pins, plugged in from the side. Its plug is the PHR-4.
- **Motor end:** assumed to be a 6-pin JST PH socket (2.0 mm pitch, four of the six pins fitted), as on the 17HS4401S and most 3D-printer motors. Its plug is the PHR-6. Check the pitch on your motor before ordering: 10.0 mm from the first pin to the sixth.

| Part | Manufacturer part | Per unit | For 5 units | LCSC | DigiKey |
|---|---|---|---|---|---|
| Plug housing, 6-way (motor end) | JST PHR-6 | 1 | 5, plus 2 spare | C157952 | 455-1162-ND |
| Plug housing, 4-way (board end) | JST PHR-4 | 1 | 5, plus 2 spare | C111514 | 455-1164-ND |
| Pre-crimped lead, AWG 24, 2 in (51 mm), a PH contact on both ends | JST ASPHSPH24K51 | 4 | 20, plus 4 spare | | 455-3081-ND |

- **This is the chosen cable** (owner's decision, 2026-11-25): ready-made 51 mm leads, accepting the loop described below.
- **No crimp tool needed.** The leads come with the contacts on; they click into the housings.
- **Length:** 51 mm is the shortest lead JST lists. The two plugs sit about 17 mm apart and both point outwards, so in the model these leads make a loop that stands about 15 mm off the motor's side. Leads crimped to 33 mm (below) bring the loop down to about 6 mm. The same lead also comes as 6 in (ASPHSPH24K152, 455-3082-ND) and 12 in (ASPHSPH24K305, 455-3083-ND).
- **Colour:** the 2 in lead is listed as black, so all four wires look the same. Fit one coil at a time.
- **Current:** the PH series is rated 2 A with AWG 24 wire. The spec runs the motor at 1.2 A RMS, which is 1.7 A at the peak.

### Alternative, not chosen: crimping your own, for a cable cut to length

| Part | Manufacturer part | Per unit | For 5 units | LCSC | DigiKey |
|---|---|---|---|---|---|
| Crimp contact | JST SPH-002T-P0.5S | 8 | 40, plus 15 spare | C111515 | 455-1127-1-ND |
| Stranded wire, AWG 24, insulation 0.9 to 1.5 mm across | any | 4 pieces of 33 mm | about 1 m | | |

- **Wire the contact takes:** AWG 30 to 24, insulation 0.9 to 1.5 mm across (JST datasheet; LCSC's listing says 0.8).
- **Do not substitute SPH-002T-P0.5L.** It is the low-insertion-force contact, and JST's datasheet says it resists vibration less.
- **Crimp tool:** JST's own hand tool is the WC-240 (DigiKey 455-1128-ND). DigiKey's PH-series note says the Engineer PA-09 also works for these contacts.
- **A cable that came with the motor** can be reused the same way: keep its motor-end plug, cut it short, and crimp four contacts for a PHR-4 onto the cut end.

### Wiring

| J3 pin | Net | Goes to |
|---|---|---|
| 1 | B1 | coil B, one end |
| 2 | B2 | coil B, other end |
| 3 | A2 | coil A, one end |
| 4 | A1 | coil A, other end |

- **The rule:** one coil on J3 pins 1 and 2, the other coil on pins 3 and 4. Pin 1 is marked on the PHR housing.
- **Motor socket:** the usual layout is one coil on pins 1 and 3 and the other on pins 4 and 6, with pins 2 and 5 empty. Makers differ, so measure on the socket's pins with a multimeter: two pins of the same coil read about 1.5 ohms; pins of different coils read open.
- **Direction:** if the motor turns the wrong way, set the driver's shaft bit in firmware or swap the two wires of one coil.

## 2. Fasteners

Per unit, with the round anchors that sit flush in the cover.

| Part | Size | Per unit | For 5 units | Example part |
|---|---|---|---|---|
| Stud | M3 threaded rod, cut to 47.7 mm | 4 | 20 (two 1 m rods) | DIN 976 rod, A2 stainless or zinc-plated steel |
| Round standoff (the anchor point) | M3 female-female, round, 4.5 mm diameter, 6 mm long, stainless | 4 | 20, plus 2 spare | RAF M1003-3005-SS |
| Spacer between motor and board | 6 mm long, 6 mm outside diameter, 3.3 mm hole | 4 | 20 | printed: `case/exports/bt-step_spacer_x4.stl` |
| Thread-locker, medium strength | | a drop per standoff | 1 bottle | Loctite 243 or similar |

- **Stud length follows the motor.** It is the motor's body length plus 7.7 mm: 40.0 + 7.7 = 47.7. That leaves 4.5 mm of thread free in the front flange for mounting screws and puts 3 mm of stud into the standoff. Measure the motor before cutting. One 1 m rod gives 20 studs only with no cut wasted, so buy two.
- **Standoff:** the cover's corner bore is 4.9 mm, made for the 4.5 mm part. Its listing says female-female but not whether the thread runs right through. The design needs 3 mm of thread from each end, so check that when the first ones arrive. A different diameter needs `round_od` changed in the model and the cover reprinted.
- **Spacers** can also be bought: a plain, unthreaded M3 spacer 6.0 mm long with an outside diameter of 6 mm (6.7 at most, to clear parts under the board). The board's mounting holes are unplated, so metal spacers are fine.
- **The motor's own four through-bolts** come out and are replaced by the studs. Keep them.

### Tools and aids, not built in

| Item | Use |
|---|---|
| Fine hacksaw or rotary cutter, small file | cutting the rod and cleaning the ends |
| 2 M3 nuts | thread one onto the rod before each cut and wind it off afterwards to re-form the cut thread |
| 1 M3 screw, 12 to 16 mm, and 1 M3 nut | driving the round standoff, as described under "Fitting the studs" in the README |

### Screws that depend on what you mount

| Item | Size | Per unit |
|---|---|---|
| Anchor screws, into the four rear threads | M3; length = thickness of the bracket (and washer) plus 2.5 to 3 mm. The thread is 3.0 mm deep, so a longer screw bottoms out on the stud. | up to 4 |
| Front mounting screws, into the motor's flange | M3, up to 4.5 mm into the flange, as on a bare NEMA 17 | up to 4 |

The model keeps two other anchor styles (`anchor='hex'` and `anchor='screw'`). They need different hardware; the README describes them.

## 3. Not confirmed

- **The motor's socket:** that it is a JST PH with 2.0 mm pitch, and which pins carry which coil.
- **The motor's body:** its length, and that its through-bolts are M3 on the 31 mm square. Both change the fastener list.
- **Where the socket sits on the motor.** The model puts it where such sockets usually are (centred on one side, 4 mm below the rear face). The loop sizes and the 33 mm lead length follow from that, so measure before cutting wire.
- **Standoff thread:** through or blind, as above.
- **Stud fitting:** the procedure for driving the round standoffs has not been tried.
- **Prices and stock:** not checked. LCSC and DigiKey numbers are from listings read on 2026-11-24.

## Sources

- JST PH series datasheet (contact wire ranges, ratings, housing sizes): https://cdn.sparkfun.com/assets/0/e/f/7/2/ePH.pdf
- DigiKey TechForum, JST PH housings, contacts, tooling and mates: https://forum.digikey.com/t/jst-ph-series-housings-contacts-tooling-mates/278
- LCSC, PHR-4: https://www.lcsc.com/product-detail/C111514.html
- LCSC, PHR-6: https://www.lcsc.com/product-detail/C157952.html
- LCSC, SPH-002T-P0.5S: https://www.lcsc.com/product-detail/C111515.html
- DigiKey, ASPHSPH24K51: https://www.digikey.com/en/products/detail/jst-sales-america-inc/ASPHSPH24K51/6009457
- MW Components (RAF), M1003-3005-SS: https://mwcomponents.com/shop/m1003-3005-ss
- DigiKey, M1003-3005-SS: https://www.digikey.de/en/products/detail/raf-electronic-hardware/M1003-3005-SS/10073313
- 6-pin motor socket layout (a general guide, not this motor's datasheet): https://dremc.freshdesk.com/support/solutions/articles/51000320084-stepper-motor-wiring
- A NEMA 17 with a 6-pin PH-compatible socket, four pins used: https://www.joy-it.net/en/products/NEMA17-03
