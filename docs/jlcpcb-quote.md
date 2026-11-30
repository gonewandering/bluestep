# JLCPCB quotes

## Current order in the cart: corrected files, 2026-11-24

From JLCONE with the files in `hardware/kicad/fab/` after the design review: 5 boards, Standard PCBA on both sides, ENIG, edge rails added by JLCPCB, parts supplied by JLCPCB. **Saved to the JLCPCB cart as `bt-step_gerbers_Y3`; not checked out.** The old cart item (`bt-step_gerbers_Y2`, pre-review files) was deleted. Screenshot of the quote before the two approval options were added: `docs/jlcpcb-quote-2026-11-24.jpg`.

| Item | Price |
|---|---|
| PCB, 5 pcs (special offer) | $8.00 |
| Surface finish: ENIG | $17.20 |
| Via covering | $0.00 |
| Confirm Production file | $1.05 |
| **PCB price** | **$26.25** |
| Setup fee | $51.50 |
| Stencil | $16.54 |
| Components (39 BOM lines) | $100.78 |
| Feeders loading fee | $60.45 |
| SMT assembly | $4.17 |
| Confirm Parts Placement | $0.45 |
| X-ray inspection | $8.25 |
| Packaging fee | $0.50 |
| Panel, large size | $0.00 |
| **Standard PCBA price** | **$242.64** |
| **Total before shipping** | **$268.89** ($53.78 per board) |

- Build time: PCB 3 days, assembly 3 to 4 days. Weight 585.9 g. Shipping is priced at checkout; the cart showed $30.97 for the earlier order.
- JLCPCB matched all 39 BOM lines, with no stock warnings.
- The placement preview was checked on both sides against the board's pin-1 positions: U1, U2, U4, C10, LED1, J1 to J4 on top; U3, U5, U6, U7, U8, D1, D2 on the bottom. All correct, in the quote and again in the saved cart item. `docs/renders/jlc_bottom_placement.jpg` shows the bottom side.
- **Confirm Production file** and **Confirm Parts Placement** are both on. JLCPCB asks for approval of its production file (within 48 hours) and of the placement (within 72 hours). If nobody answers in that time it proceeds automatically; the "Do not confirm automatically" boxes could not be ticked from the automation and are off.
- Customs product description, chosen by the user: Research/Education/DIY/Entertainment, Programmable Controller, HS code 853890. The cart's detail view shows this field as `jlcpcb_missing_text`, a display fault in the app.
- File type on the BOM step: "Complete File, proceed with my own files", panel 1 x 1.

The first order saved in the cart (2026-11-23, now deleted) used the pre-review files, and its placement file had every bottom-side part at 0 or 180 degrees turned half round: the buck regulator U5, both eFuses U6 and U7, and the TVS diode D2. `export_fab.py` now mirrors bottom-side rotations for JLCPCB.

## JLCONE project (2026-11-24)

The board also has a project in JLCONE: **Projects, My Projects, BT-Step**. It is a place to keep the parts list, files and orders together; it does not change the order in the cart.

- **Components tab:** all 39 BOM lines from `hardware/kicad/fab/bt-step_bom_jlc.csv`, entered by JLCPCB part number, with the quantity per board (for example 10 of the 10 k resistor C25744). The list runs over two pages and shows live JLCPCB stock. The lowest stock on the day was the encoder MT6701CT-STD-R (C3003196) at about 317.
- **Files tab:** `bt-step_gerbers.zip` is listed under PCB with JLCPCB's board preview. The BOM and placement file from `hardware/kicad/fab/` were uploaded in the same form and accepted, but the tab does not list them as separate entries. The "Order Now" button on the file card starts a new order from these files; it was not pressed.
- **Cover:** `docs/renders/board_iso.png`.
- **Orders tab:** empty. It only accepts an order number, so the cart item can be linked after checkout ("Add previous orders").
- **Dates:** start and due date are both 2026-11-24, the form's default. No due date was chosen.
- The "Add to Cart" and "Request Quotes" buttons on the Components tab buy loose parts into JLCPCB inventory. They are not needed for the assembled-board order, which already includes the parts.

# Earlier quotes (superseded)

## 2026-11-23 (pre-layout)

## Bare PCB (live instant quote, cart.jlcpcb.com/quote)

Specs entered: FR-4, **4 layers, 40 × 40 mm, qty 5**, 1.6 mm, green, ENIG, 1 oz outer / 0.5 oz inner, 0.3 mm min via, single PCB (no panel).

| Item | Price |
|---|---|
| PCB, 5 pcs ("Special Offer") | **$8.00** web price ($2.00 in JLCPCB's desktop app) |
| ENIG surface finish | $0.00 |
| Build time | 3–4 days |
| Shipping estimate | $25.99, UPS Express Saver (DDP), 2–4 business days |

JLCPCB won't price assembly until Gerbers are uploaded ("Please upload Gerber files before proceeding to PCB Assembly"). The figures below are estimates.

## JLCPCB quote for the routed board v0.2 (real quote, 2026-11-23)

Superseded: made with the files from before the design review, and with wrong bottom-side rotations.

From JLCONE (JLCPCB's desktop app) with the fab files uploaded: 5 boards, Standard PCBA on both sides, ENIG, edge rails added by JLCPCB, parts supplied by JLCPCB. Nothing was saved to the cart or ordered. Screenshot: `docs/jlcpcb-quote-2026-11-23.jpg`.

| Item | Price |
|---|---|
| PCB, 5 pcs (special offer) | $8.00 |
| Surface finish: ENIG | $17.20 |
| Via covering | $0.00 |
| **PCB price** | **$25.20** |
| Setup fee | $51.50 |
| Stencil | $16.54 |
| Components (38 BOM lines) | $100.71 |
| Feeders loading fee | $58.90 |
| SMT assembly | $4.13 |
| X-ray inspection | $8.25 |
| Packaging fee | $0.50 |
| Panel, large size | $0.00 |
| **Standard PCBA price** | **$240.53** |
| **Total before shipping** | **$265.73** ($53.15 per board) |

- Build time: PCB 3 days, assembly 3-4 days at no charge (2-3 days costs $49.63 more).
- Shipping is not on this page; it is priced at checkout. Order weight is 585.9 g. The earlier $25.99 was for the bare boards alone at about 0.2 kg.
- Choosing leaded HASL instead of ENIG would save the $17.20. ENIG is the safer finish for the 0.4 mm-pitch PD chip and the QFN parts.
- JLCPCB matched all 38 BOM lines to in-stock parts, and its top-side placement preview looked correct. The bottom-side preview was not checked in detail.

## Earlier estimate for the routed board (superseded by the quote above)

Part prices, stock and library class come from JLCPCB's parts data for all 42 BOM lines (every line was in stock).
Fees are JLCPCB's published Standard (double-sided) PCBA rates. This is an estimate, not a JLCPCB quote: the real one needs the fab files uploaded.

| Item | 5 assembled | 2 assembled (5 bare boards) |
|---|---|---|
| Bare PCB, 5 pcs (live quote) | $8.00 | $8.00 |
| Setup, both sides | $51.12 | $51.12 |
| Stencils, both sides | $16.42 | $16.42 |
| Part loading fee, 42 unique parts x $1.53 | $64.26 | $64.26 |
| Solder joints, 314 per board | $2.67 | $1.07 |
| Components | $105.46 | $54.24 |
| **Subtotal** | **$247.93** | **$195.10** |
| Shipping (the $25.99 quoted for the bare board; duties will be higher on this value) | ~$26+ | ~$26+ |
| **Total** | **~$274** (~$55 per board) | **~$221** (~$110 per board) |

Components are $21.09 per board at quantity 5. The largest lines for 5 boards: TMC5240 $35.61, ESP32-S3-MINI-1U $23.71, two eFuses per board $11.46, MT6701 $9.52 (minimum 6), motor connector $9.04 (minimum 28).

About $140 of the subtotal is fixed (board, setup, stencils, loading fees), so the per-board cost falls quickly with quantity.

Not included: the motor, encoder magnet, antenna, screws and cables, and any import duty beyond what JLCPCB's DDP shipping covers.

## Earlier pre-layout estimate (superseded)

Fee rates are from JLCPCB's [PCBA price page](https://jlcpcb.com/help/article/pcb-assembly-price). Part prices are approximate LCSC prices at prototype quantities.

**Option A — Economic PCBA, top side only. Hand-solder the MT6701 (one SOP-8) on the underside.**

| Item | 5 boards |
|---|---|
| PCB | $8.00 |
| Setup + stencil | $8.18 + $1.53 |
| Solder joints (~330/board × $0.0016) | ~$2.70 |
| Extended-part loading fee ($3.07 × ~13–19 unique parts; Basic and "Preferred Extended" parts are free) | ~$40–58 |
| Components (~$16.50/board excl. MT6701) | ~$83 |
| Shipping | ~$26 |
| **Total** | **≈ $170–190** (≈ $34–38 per board) |

Caveat: the MT6701CT-STD-R shows 465 in stock at JLC but 0 at LCSC. Hand-soldering it means buying it elsewhere.

**Option B — Standard PCBA, double-sided (JLC places the MT6701 too).**
Setup $51.12, stencil $16.42, and $1.53 loading fee per unique part (~35 parts, about $54), plus the same PCB, components and shipping.
**Total ≈ $240–260** for 5.

## Ways to bring it down (layout phase)

- Swap odd resistor values for JLC Basic values: 187 k → 180 k (OVLO 22.8 V), 31.6 k (3.3 V FB), 1.33 k and 1.1 k (ILIM). Each swap saves $3.07 on Economic.
- Put the MT6701 on the top side and sense the magnet through the PCB. This only works with a thinner board (0.8–1.0 mm) and needs an air-gap check, but it allows single-sided Economic assembly with every part placed by JLC.
- Order 2 assembled boards instead of 5. The parts cost scales, but the fixed fees don't.

## To get a real quote (files are ready)

Upload these three files at cart.jlcpcb.com/quote, with PCB Assembly switched on and **both sides** selected:

- `hardware/kicad/fab/bt-step_gerbers.zip`
- `hardware/kicad/fab/bt-step_bom_jlc.csv`
- `hardware/kicad/fab/bt-step_cpl_jlc.csv`

The board as routed has 71 parts (33 top, 38 bottom), so it needs Standard (double-sided) assembly.
Check part rotations in JLCPCB's placement preview; generated CPL files often need a few corrected by hand.
