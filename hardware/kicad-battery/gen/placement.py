"""Hand-planned placement for the BT-Step board. ref: (side, x, y, rotation_deg), mm from board centre.

Blocks (top view, +x right, +y down):
  top    : ESP32 north; TMC5240 centre-south with its support parts; USB-C PD chip beside the IN pins;
           sense dividers / decoupling beside the ESP32 pins they serve; LED + button in the north corners
  bottom : buck converter under the ESP32 (north-west); USB ESD right at the IN data vias;
           VMOT eFuse south-west on the In2 plane split; OUT eFuse east by J2; encoder dead centre;
           driver supply caps under the driver
In2 is split: VBUS_IN north of y = 2.9, VMOT south of it, with a VBUS_OUT island under J2.
"""

PLACE = {
    # ================= TOP =================
    # fixed by the case
    'U1': ('T', 0.0, -11.6, 0),        # ESP32-S3-MINI-1U
    'J1': ('T', -14.9, 0.0, 270),      # USB-C IN
    'J2': ('T', 14.9, 0.0, 90),        # USB-C OUT
    'J3': ('T', 3.2, 14.65, 180),      # motor (battery variant: 1.7 mm east of the base board, to make room for J5)
    'J4': ('T', 16.71, 8.5, 90),       # AUX (battery variant: moved to the east edge, south of USB-C OUT)
    'J5': ('T', -7.6, 15.0, 0),        # battery (battery variant): pin 1 west = pack -, pin 2 east = pack +
    'U2': ('T', 2.5, 4.5, 180),        # TMC5240
    'C10': ('T', -7.5, 5.4, 90),       # 47 uF VMOT bulk (battery variant: 0.8 mm north, clear of J5's pads)
    'SW1': ('T', -15.3, -8.2, 180),    # BOOT / pair
    'LED1': ('T', 12.2, -10.6, 0),
    # USB-C PD sink beside the IN pad column
    'U4': ('T', -9.2, -4.2, 180),
    'C1': ('T', -10.9, -6.2, 180),
    'R1': ('T', -8.1, -1.9, 270),
    # ESP32 decoupling, EN RC, VBUS sense divider
    'C21': ('T', -10.2, -16.6, 90),
    'C22': ('T', -8.5, -16.3, 90),
    'C2': ('T', -8.5, -13.6, 270),
    'R6': ('T', -9.7, -13.6, 270),
    'R5': ('T', -10.9, -13.6, 90),
    'C23': ('T', 8.5, -17.0, 270),
    'R27': ('T', 9.7, -17.0, 90),
    # LED resistors
    'R29': ('T', 9.3, -9.5, 180),
    'R30': ('T', 9.3, -10.6, 180),
    'R31': ('T', 9.3, -11.7, 180),
    # TMC5240 support
    'R16': ('T', 4.25, 0.75, 90),
    'C12': ('T', 3.25, 0.75, 90),
    'C13': ('T', 2.25, 0.75, 90),
    'R17': ('T', 0.3, -2.6, 90),
    'C14': ('T', -1.6, 6.3, 270),
    'C15': ('T', -1.2, 8.5, 180),
    # AUX input (battery variant: beside J4 on the east edge)
    'R23': ('T', 12.9, 8.5, 180),
    'R24': ('T', 12.9, 9.6, 180),
    # battery variant: QON isolation diode by the button, charger I2C / INT pull-ups by the ESP32 pins
    'D3': ('T', -14.6, -10.7, 180),
    'R56': ('T', -11.2, -9.6, 0),
    'R57': ('T', -11.2, -8.55, 0),
    'R58': ('T', -11.2, -7.5, 0),
    # battery variant: four level LEDs in a column on the east edge (25 % at the south end), resistors beside them
    'LED2': ('T', 18.2, -5.7, 180),
    'LED3': ('T', 18.2, -7.0, 180),
    'LED4': ('T', 18.2, -8.3, 180),
    'LED5': ('T', 18.2, -9.6, 180),
    'R60': ('T', 15.9, -5.7, 0),
    'R61': ('T', 15.9, -7.0, 0),
    'R62': ('T', 15.9, -8.3, 0),
    'R63': ('T', 15.9, -9.6, 0),
    # USB-C OUT CC pull-ups and sense
    'R37': ('B', 7.3, -5.9, 180),
    'R39': ('T', -9.0, -11.7, 0),
    'R38': ('B', 10.6, -5.9, 0),
    'R40': ('T', -9.0, -10.65, 0),

    # ================= BOTTOM =================
    'U3': ('B', 0.0, 0.0, 90),         # MT6701 on the shaft axis
    'C20': ('B', -4.5, 0.0, 90),
    'U8': ('B', -8.35, 0.0, 90),        # USBLC6 at the IN data vias
    # buck under the ESP32
    'U5': ('B', -4.6, -9.2, 0),
    'L1': ('B', -4.6, -13.6, 0),
    'C5': ('B', -2.6, -9.7, 90),
    'C6': ('B', -2.6, -7.7, 270),
    'R8': ('B', -4.0, -7.05, 270),
    'R7': ('B', -5.3, -7.05, 90),
    'C4': ('B', -6.55, -9.7, 90),
    'C3': ('B', -8.6, -9.7, 90),
    'C7': ('B', -8.0, -14.0, 270),
    'C8': ('B', -10.2, -14.0, 270),
    'D1': ('B', -13.2, -8.7, 90),      # VBUS_IN TVS
    # battery variant: VMOT eFuse moved beside the charger's SYS output (was on the VBUS_IN / VMOT plane split)
    'U6': ('B', -4.6, 8.0, 0),         # IN bar x = -4.37 (fed from the south), OUT bar x = -4.86 (vias north)
    'R13': ('B', -7.0, 7.35, 0),       # ILM
    'C9': ('B', -6.9, 8.4, 0),         # dVdt
    'R9': ('B', -2.8, 6.9, 90),        # EN pull-down
    'R11': ('B', -1.75, 6.9, 90),      # OVLO lower
    'R10': ('B', -0.7, 6.3, 90),       # OVLO upper (from VSYS)
    'R14': ('B', -7.0, 3.6, 180),      # VMOT sense divider
    'R15': ('B', -5.0, 3.6, 180),
    'C11': ('B', -6.0, 4.7, 0),
    'D2': ('B', 16.3, 8.6, 90),        # VMOT TVS (battery variant: moved to the east side, on the VMOT plane)
    # ---- battery variant: charger group under the battery connector J5 ----
    'U9': ('B', -7.6, 15.3, 90),       # BQ25798: power pins east, BAT north, VBUS south, logic west
    'L2': ('B', -1.9, 14.5, 90),       # 1 uH: SW2 pad north, SW1 pad south
    'Q1': ('B', -6.53, 10.4, 270),     # ship FET: gate over the SDRV pin, source beside the BAT pins, drain north
    'C39': ('B', -9.8, 9.3, 0),        # BAT bulk
    'C42': ('B', -8.55, 11.65, 90),    # BTST2
    'R55': ('B', -9.6, 11.65, 90),     # BATP sense series
    'R50': ('B', -10.65, 11.65, 90),   # PROG
    'R52': ('B', -11.7, 11.65, 90),    # ILIM lower
    'C36': ('B', -3.75, 11.0, 180),    # SYS 100n, on the SYS column
    'C37': ('B', 0.25, 10.9, 180),     # SYS bulk (ground pads sit between J3's pads on the other side)
    'C38': ('B', 4.25, 10.9, 180),
    'C32': ('B', -4.2, 18.5, 180),     # PMID 100n at the foot of the PMID column
    'C33': ('B', -1.4, 18.72, 0),      # PMID bulk, in a row under the PMID trunk
    'C34': ('B', 2.15, 18.72, 0),
    'C35': ('B', 5.7, 18.72, 0),
    'C31': ('B', -6.1, 18.75, 180),    # VBUS 100n under the VBUS pins
    'C30': ('B', -10.0, 7.2, 180),     # VBUS bulk, on the In2 VBUS_IN strip
    'C40': ('B', -8.6, 18.95, 0),      # REGN
    'C41': ('B', 1.15, 16.1, 0),       # BTST1, beside the inductor's SW1 pad
    'R51': ('B', -8.2, 5.15, 90),      # ILIM upper
    'R53': ('B', -9.3, 5.15, 90),      # TS upper
    'R54': ('B', -10.4, 5.15, 90),     # TS lower
    'RT1': ('B', -11.5, 5.15, 90),     # NTC
    # driver supply caps under the driver
    'C18': ('B', -1.6, 9.0, 0),        # (battery variant: row moved 0.6 east, 0.4 north, away from U6 and the SYS caps)
    'C16': ('B', 1.5, 9.0, 0),
    'C17': ('B', 4.6, 9.0, 0),
    'C19': ('B', 7.7, 9.0, 0),
    # OUT eFuse by J2
    'U7': ('B', 9.2, 0.0, 180),
    'R33': ('B', 6.92, 0.23, 180),
    'R34': ('B', 7.4, -1.3, 90),
    'R32': ('B', 6.9, 1.5, 0),
    'C24': ('B', 11.5, -1.2, 180),
    'R36': ('B', 11.5, 0.4, 180),
    'C25': ('B', 10.6, 3.6, 0),
    'R41': ('B', 10.6, 5.2, 0),
}

SILK = [
    ('IN', -15.3, 6.3, 1.0, 'T'),
    ('OUT', 15.3, 6.3, 1.0, 'T'),
    ('BT-Step v0.2', 0.0, 16.5, 1.0, 'B'),
]


# --------------------------------------------------------------------------- scripted copper
# Locked fan-out for pins an autorouter handles badly, plus the two TMC5240 signal buses.
def copper(board, fps, nets, pad_xy):
    import pcbnew
    mm = pcbnew.FromMM
    CX = CY = 100.0
    T, B = pcbnew.F_Cu, pcbnew.B_Cu

    def P(ref, num):
        return pad_xy(fps[ref], num)

    def net_of(ref, num):
        return next(p.GetNet() for p in fps[ref].Pads() if p.GetNumber() == num)

    def track(net, layer, pts, w=0.2):
        for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
            t = pcbnew.PCB_TRACK(board)
            t.SetStart(pcbnew.VECTOR2I(mm(CX + x0), mm(CY + y0)))
            t.SetEnd(pcbnew.VECTOR2I(mm(CX + x1), mm(CY + y1)))
            t.SetLayer(layer); t.SetWidth(mm(w)); t.SetNet(net); t.SetLocked(True)
            board.Add(t)

    def via(net, x, y, d=0.6, drill=0.3):
        v = pcbnew.PCB_VIA(board)
        v.SetPosition(pcbnew.VECTOR2I(mm(CX + x), mm(CY + y)))
        v.SetViaType(pcbnew.VIATYPE_THROUGH)
        v.SetWidth(mm(d)); v.SetDrill(mm(drill)); v.SetNet(net); v.SetLocked(True)
        board.Add(v)

    gnd = nets['GND']

    # 1. via-in-pad: ESP32 ground pads, TMC5240 thermal pad (3 x 3), CH224Q pad
    for p in fps['U1'].Pads():
        if p.GetNumber() in ('61', '62', '63', '64', '65') and pcbnew.ToMM(p.GetSize().x) > 0.5:
            v = p.GetPosition()
            via(gnd, pcbnew.ToMM(v.x) - CX, pcbnew.ToMM(v.y) - CY)
    ux, uy = P('U2', '33')
    for dx in (-1.0, 0.0, 1.0):
        for dy in (-1.0, 0.0, 1.0):
            via(gnd, ux + dx, uy + dy)
    via(gnd, *P('U4', '11'), d=0.5)

    # 2. TMC5240 ground pins straight into the thermal pad
    for num in ('2', '4', '6', '7', '8', '10', '30', '32'):
        px, py = P('U2', num)
        vert = abs(py - uy) > abs(px - ux)              # pad on the north/south side: run in y
        sm = (1 if py < uy else -1) if vert else (1 if px < ux else -1)
        cross = (px - ux) if vert else (py - uy)
        if abs(cross) <= 1.3:
            end = [(px, py + sm * 0.95)] if vert else [(px + sm * 0.95, py)]
        else:                                           # corner pin: out 0.66, then 45 degrees onto the pad
            sc = -1 if cross > 0 else 1
            end = [(px, py + sm * 0.66), (px + sc * 0.35, py + sm * 1.01)] if vert else \
                  [(px + sm * 0.66, py), (px + sm * 1.01, py + sc * 0.35)]
        track(gnd, T, [(px, py)] + end, 0.2)

    # 3. motor outputs to J3 and VS pins into the In2 VMOT plane
    for pin, jpin, stub in (('18', '1', 0.69), ('19', '2', 1.59), ('22', '3', 1.59), ('23', '4', 0.69)):
        (px, py), (jx, jy) = P('U2', pin), P('J3', jpin)
        n = net_of('U2', pin)
        assert n.GetNetname() == net_of('J3', jpin).GetNetname(), (pin, jpin)
        y1 = py + stub
        y2 = y1 + abs(px - jx)
        track(n, T, [(px, py), (px, y1), (jx, y2)], 0.3)
        track(n, T, [(jx, y2), (jx, jy)], 0.5)
    vmot = nets['VMOT']
    (x20, y20), (x21, _) = P('U2', '20'), P('U2', '21')
    vc = ((x20 + x21) / 2, y20 + 0.94)
    track(vmot, T, [(x20, y20), vc], 0.3); track(vmot, T, [(x21, y20), vc], 0.3); via(vmot, *vc)
    for num, dx in (('17', -0.75), ('24', 0.75)):
        px, py = P('U2', num)
        track(vmot, T, [(px, py), (px + dx, py + 0.69)], 0.3); via(vmot, px + dx, py + 0.69)

    # 4. the two signal buses, ESP32 bottom-row pins -> TMC5240, top layer, no crossings
    west = (('19', '13'), ('20', '12'), ('21', '11'), ('22', '9'))          # OV, DIAG1, DIAG0, DRV_ENN
    for epin, tpin in west:
        (px, py), (tx, ty) = P('U1', epin), P('U2', tpin)
        n = net_of('U1', epin); assert n.GetNetname() == net_of('U2', tpin).GetNetname()
        track(n, T, [(px, py), (px, ty - 0.3), (px + 0.3, ty), (tx, ty)], 0.2)
    east = (('25', '31'), ('26', '29'), ('27', '28'), ('28', '27'), ('29', '26'), ('30', '25'))   # AUX, MISO, MOSI, SCK, CSN, SLEEPN
    for k, (epin, tpin) in enumerate(east):
        (px, py), (tx, ty) = P('U1', epin), P('U2', tpin)
        n = net_of('U1', epin); assert n.GetNetname() == net_of('U2', tpin).GetNetname(), (epin, tpin)
        xl, yh = 5.9 + 0.35 * k, -0.6 - 0.4 * k
        track(n, T, [(px, py), (px, yh - 0.3), (px + 0.3, yh), (xl - 0.3, yh), (xl, yh + 0.3),
                     (xl, ty - 0.3), (xl - 0.3, ty), (tx, ty)], 0.2)

    # (battery variant: no R21, so no SLEEPN pull-up tap)

    # 5. ESP32 pins that leave on the bottom layer: short stub to a via just inside (or below) the pad row
    for pin, (vx, vy) in (('23', (0.0, -5.6)), ('24', (0.85, -5.6)),
                          ('32', (5.9, -6.5)), ('33', (5.9, -7.35)), ('34', (5.9, -8.2)),
                          ):
        n = net_of('U1', pin)
        track(n, T, [P('U1', pin), (vx, vy)], 0.2); via(n, vx, vy, d=0.5)
    for pin in ('16', '17'):                       # VMOT_EN, VMOT_FLTn: dog-leg south-east to a via
        px, py = P('U1', pin); n = net_of('U1', pin)
        track(n, T, [(px, py), (px, py + 0.45), (px + 0.85, py + 1.3)], 0.2); via(n, px + 0.85, py + 1.3, d=0.5)

    # 6. USB-C IN: data pads to staggered vias, joined under the board straight into the ESD chip;
    #    CC pads straight to the PD chip on top; VBUS pads into the In2 VBUS_IN plane
    for pad, vx in (('A6', -11.2), ('B6', -11.2), ('B7', -10.5), ('A7', -10.5)):
        px, py = P('J1', pad); n = net_of('J1', pad)
        track(n, T, [(px, py), (vx, py)], 0.2); via(n, vx, py, d=0.5)
    dp, dn = nets['USB_DP'], nets['USB_DN']
    (d1x, d1y), (d3x, d3y) = P('U8', '1'), P('U8', '3')
    assert net_of('U8', '1').GetNetname() == 'USB_DP' and d1y > 0 > d3y
    track(dp, B, [(-11.2, P('J1', 'A6')[1]), (-11.2, P('J1', 'B6')[1]), (-11.0, d1y), (d1x, d1y)], 0.2)
    track(dn, B, [(-10.5, P('J1', 'A7')[1]), (-10.5, P('J1', 'B7')[1]), (-10.3, d3y), (d3x, d3y)], 0.2)
    (ax, ay), (bx, by) = P('J1', 'A5'), P('J1', 'B5')
    (c6x, c6y), (c7x, c7y) = P('U4', '6'), P('U4', '7')
    assert net_of('J1', 'A5').GetNetname() == net_of('U4', '6').GetNetname()
    track(net_of('J1', 'A5'), T, [(ax, ay), (c6x - 0.55, ay), (c6x, ay - 0.55), (c6x, c6y)], 0.15)
    track(net_of('J1', 'B5'), T, [(bx, by), (c7x - 0.4, by), (c7x, by - 0.4), (c7x, c7y)], 0.15)
    vin = nets['VBUS_IN']
    for pad in ('A4B9', 'B4A9'):
        px, py = P('J1', pad)
        s = 1 if py > 0 else -1     # battery variant: both pads alike, In2 is VBUS_IN on this whole edge
        track(vin, T, [(px, py), (-11.2, py), (-11.2, py + s * 0.7)], 0.5)
        via(vin, -11.2, py); via(vin, -11.2, py + s * 0.7)
    px, py = P('U4', '8')
    track(vin, T, [(px, py), (px + 0.15, py + 1.07)], 0.2); via(vin, px + 0.15, py + 1.07, d=0.5)

    # 7. USB-C OUT: VBUS pads into the In2 VBUS_OUT island
    vout = nets['VBUS_OUT']
    for pad in ('A4B9', 'B4A9'):
        px, py = P('J2', pad); s = 1 if py > 0 else -1
        track(vout, T, [(px, py), (11.2, py), (11.2, py + s * 0.7)], 0.5)
        via(vout, 11.2, py); via(vout, 11.2, py + s * 0.7)

    # 8. eFuse power bars: IN leaves one end, OUT the other, two vias each
    (ix, iy), (ox, oy) = P('U6', '5'), P('U6', '6')          # VMOT eFuse (battery variant): IN from the south (VSYS,
    assert net_of('U6', '5').GetNetname() == 'VSYS'          # see the charger section), OUT north into the In2 VMOT plane
    track(vmot, B, [(ox, oy), (ox, oy - 2.0), (ox - 0.7, oy - 2.0)], 0.3)
    via(vmot, ox, oy - 2.0); via(vmot, ox - 0.7, oy - 2.0)
    (ix, iy), (ox, oy) = P('U7', '5'), P('U7', '6')          # OUT eFuse: IN north, OUT south into the island
    track(vin, B, [(ix, iy), (ix, -2.6)], 0.3); via(vin, ix, -1.9); via(vin, ix, -2.6)
    track(vout, B, [(ox, oy), (ox, 2.6)], 0.3); via(vout, ox, 1.9); via(vout, ox, 2.6)

    # 9. CH224Q north row (0.4 mm pitch): I2C straight up and across to the ESP32, PG round the east side,
    #    VHV to a via beside the pin; VMOT eFuse ground pin to its neighbour resistor and a via
    (sx, sy), (dx_, dy_) = P('U4', '2'), P('U4', '3')
    scl, sda = net_of('U4', '2'), net_of('U4', '3')
    (e14x, e14y), (e13x, e13y) = P('U1', '14'), P('U1', '13')
    assert scl.GetNetname() == net_of('U1', '14').GetNetname() and sda.GetNetname() == net_of('U1', '13').GetNetname()
    track(scl, T, [(sx, sy), (sx, e14y + 0.3), (sx + 0.3, e14y), (e14x, e14y)], 0.15)
    track(sda, T, [(dx_, dy_), (dx_, e13y + 0.3), (dx_ + 0.3, e13y), (e13x, e13y)], 0.15)
    (gx, gy), (e15x, e15y) = P('U4', '10'), P('U1', '15')
    pg = net_of('U4', '10'); assert pg.GetNetname() == net_of('U1', '15').GetNetname()
    track(pg, T, [(gx, gy), (-7.75, gy), (-7.75, e15y + 0.45), (-7.4, e15y + 0.1), (e15x, e15y)], 0.15)
    hx, hy = P('U4', '1')
    track(vin, T, [(hx, hy), (hx, hy - 0.25), (hx + 0.4, hy - 0.62)], 0.2); via(vin, hx + 0.4, hy - 0.62, d=0.5)
    # (battery variant: U6 has moved; its ground pin and R13 are left to the router and the bottom pour)

    # 10. USB data pair on the bottom: from the vias under the ESP32 straight to the ESD chip's MCU-side pins
    (p4x, p4y), (p6x, p6y) = P('U8', '4'), P('U8', '6')
    assert net_of('U8', '4').GetNetname() == 'USB_DN' and net_of('U8', '6').GetNetname() == 'USB_DP' and p4y < p6y
    track(dn, B, [(0.0, -5.6), (-6.1, -5.6), (-6.4, -5.3), (-6.4, p4y - 0.3), (-6.7, p4y), (p4x, p4y)], 0.2)
    track(dp, B, [(0.85, -5.6), (0.85, -5.3), (0.55, -5.0), (-5.6, -5.0), (-5.9, -4.7), (-5.9, p6y - 0.3),
                  (-6.2, p6y), (p6x, p6y)], 0.2)

    # 11. USB-C OUT CC lines: pull-up taps by J2, then under the board along the free north strip to the
    #     series resistors beside the ESP32 ADC pins (the only two nets that must cross the whole board)
    cc1, cc2 = nets['OUT_CC1'], nets['OUT_CC2']
    (a5x, a5y), (b5x, b5y) = P('J2', 'A5'), P('J2', 'B5')
    assert net_of('J2', 'A5').GetNetname() == 'OUT_CC1' and a5y > 0 > b5y
    (r37x, r37y), (r38x, r38y) = P('R37', '2'), P('R38', '2')
    assert net_of('R37', '2').GetNetname() == 'OUT_CC1' and net_of('R38', '2').GetNetname() == 'OUT_CC2'
    track(cc1, T, [(a5x, a5y), (8.6, a5y), (8.3, a5y - 0.3), (8.3, -3.9)], 0.15)
    track(cc2, T, [(b5x, b5y), (9.9, b5y), (9.6, b5y - 0.3), (9.6, -3.9)], 0.15)
    via(cc1, 8.3, -3.9, d=0.5); via(cc2, 9.6, -3.9, d=0.5)
    track(cc1, B, [(8.3, r37y), (r37x, r37y)], 0.15)      # pull-up taps on the bottom lanes
    track(cc2, B, [(9.6, r38y), (r38x, r38y)], 0.15)
    (r39x, r39y), (r40x, r40y) = P('R39', '1'), P('R40', '1')
    assert net_of('R39', '1').GetNetname() == 'OUT_CC1' and net_of('R40', '1').GetNetname() == 'OUT_CC2'
    track(cc1, B, [(8.3, -3.9), (8.3, -17.1), (8.0, -17.4), (-11.05, -17.4), (-11.35, -17.1), (-11.35, r39y - 0.3),
                   (-11.05, r39y), (-10.5, r39y)], 0.15)
    track(cc2, B, [(9.6, -3.9), (9.6, -17.6), (9.3, -17.9), (-11.45, -17.9), (-11.75, -17.6), (-11.75, r40y - 0.3),
                   (-11.45, r40y), (-10.5, r40y)], 0.15)
    via(cc1, -10.5, r39y, d=0.5); via(cc2, -10.5, r40y, d=0.5)
    track(cc1, T, [(-10.5, r39y), (r39x, r39y)], 0.15)
    track(cc2, T, [(-10.5, r40y), (r40x, r40y)], 0.15)

    # 12. 3V3 for the DRV_ENN pull-up (boxed in by the two buses): via down, then under the encoder to its VDD pin
    v33 = nets['+3V3']
    (rx, ry), (u3x, u3y) = P('R17', '1'), P('U3', '2')
    assert net_of('R17', '1').GetNetname() == '+3V3' and net_of('U3', '2').GetNetname() == '+3V3'
    track(v33, T, [(rx, ry), (rx, ry + 0.75)], 0.2); via(v33, rx, ry + 0.75, d=0.5)
    track(v33, B, [(rx, ry + 0.75), (-0.9, 0.0), (-1.5, u3y), (u3x, u3y)], 0.2)

    # 13. OUT eFuse OVLO divider: its VBUS_IN end gets its own via into the plane
    rx, ry = P('R33', '1'); assert net_of('R33', '1').GetNetname() == 'VBUS_IN'
    track(vin, B, [(rx, ry), (rx, -2.9), (rx + 0.24, -3.4)], 0.2); via(vin, rx + 0.24, -3.4, d=0.5)

    # 14. encoder SSI: three nested lanes on the bottom from the vias under the ESP32 to the MT6701
    for k, (epin, upin) in enumerate((('32', '8'), ('33', '7'), ('34', '6'))):       # CSN, CLK, DO
        n = net_of('U1', epin); assert n.GetNetname() == net_of('U3', upin).GetNetname(), (epin, upin)
        vy = P('U1', epin)[1]; (ux_, uy_) = P('U3', upin)
        xl = 5.7 - 0.4 * k
        track(n, B, [(5.9, vy), (xl, vy + (5.9 - xl)), (xl, uy_ - 0.3), (xl - 0.3, uy_), (ux_, uy_)], 0.2)

    # 15. short local links the autorouter tends to box in
    drv = net_of('R17', '2'); assert drv.GetNetname() == 'TMC_DRV_ENN'
    track(drv, T, [P('R17', '2'), (P('U1', '22')[0], P('R17', '2')[1])], 0.2)                 # pull-up onto its lane
    for pin, ref in (('1', 'R16'), ('3', 'C12'), ('5', 'C13')):                             # TMC pins to their parts
        track(net_of('U2', pin), T, [P('U2', pin), P(ref, '1')], 0.2)
        assert net_of('U2', pin).GetNetname() == net_of(ref, '1').GetNetname(), ref
    cx_, cy_ = P('C13', '1')                                                                # 3V3 at the TMC: via under the encoder body
    track(v33, T, [(cx_, cy_), (1.25, 1.1)], 0.2); via(v33, 1.25, 1.1, d=0.5)
    track(v33, B, [(1.25, 1.1), (-0.9, 0.0)], 0.2)
    (c20x, c20y), (u1x, u1y) = P('C20', '1'), P('U3', '1')                                   # encoder VDD pins + decoupling
    assert net_of('C20', '1').GetNetname() == '+3V3'
    track(v33, B, [(c20x, c20y), (-3.5, u3y), (u3x, u3y)], 0.25)
    track(v33, B, [(-3.5, u3y), (-3.5, u1y), (u1x, u1y)], 0.25)
    (e5x, e5y) = P('U8', '5'); assert net_of('U8', '5').GetNetname() == '+3V3'                # ESD chip rail: hop over the USB lanes on top
    track(v33, B, [(e5x, e5y), (-8.35, e5y)], 0.2); via(v33, -8.35, e5y, d=0.5)
    track(v33, T, [(-8.35, e5y), (-5.2, e5y)], 0.2); via(v33, -5.2, e5y, d=0.5)
    track(v33, B, [(-5.2, e5y), (-5.2, c20y), (c20x, c20y)], 0.2)
    # (battery variant: R10's top end is on VSYS and is left to the router)

    # 16. ground for the VBUS sense divider (its two ground pads sit in a pocket of the top pour)
    (g1x, g1y), (g2x, g2y) = P('R6', '2'), P('C2', '2')
    assert net_of('R6', '2').GetNetname() == 'GND' and net_of('C2', '2').GetNetname() == 'GND'
    track(gnd, T, [(g1x, g1y), ((g1x + g2x) / 2, g1y), (g2x, g2y)], 0.2); via(gnd, (g1x + g2x) / 2, g1y, d=0.5)

    # ================= battery variant: charger power stage, all on the bottom layer =================
    # U9 sits under J5 with its five power fingers facing east (north to south: SYS, SW2, GND, SW1, PMID).
    # In2 under it is a ground island, so every loop closes through the plane 0.2 mm above.
    vsys, vbat, pack = nets['VSYS'], nets['VBAT'], nets['VBAT_PACK']
    pmid, sw1, sw2 = nets['CHG_PMID'], nets['CHG_SW1'], nets['CHG_SW2']
    for pin, name in (('25', 'VSYS'), ('26', 'CHG_SW2'), ('27', 'GND'), ('28', 'CHG_SW1'), ('29', 'CHG_PMID'),
                      ('22', 'VBAT'), ('2', 'VBUS_IN'), ('24', 'CHG_SDRV')):
        assert net_of('U9', pin).GetNetname() == name, (pin, name)
    (sysx, sysy), (s2x, s2y), (gx, gy), (s1x, s1y), (pmx, pmy) = (P('U9', n) for n in ('25', '26', '27', '28', '29'))
    assert sysy < s2y < gy < s1y < pmy and gx > P('U9', '12')[0], 'U9 orientation'

    def gvia(ref, dx, dy, add_via=True):
        """Ground via beside a capacitor's ground pad (not in the pad: an open via there robs the joint of solder)."""
        px, py = P(ref, '2'); assert net_of(ref, '2').GetNetname() == 'GND', ref
        track(gnd, B, [(px, py), (px + dx, py + dy)], 0.3)
        if add_via:
            via(gnd, px + dx, py + dy, d=0.5)

    # 17. ground finger: under the chip to a field of vias (the only ground pin, and the main heat path)
    track(gnd, B, [(gx, gy), (gx - 0.75, gy)], 0.22)
    track(gnd, B, [(gx - 0.75, gy), (gx - 2.47, gy)], 0.5)
    via(gnd, gx - 1.07, gy, d=0.5)
    for dx in (-1.77, -2.47):
        track(gnd, B, [(gx + dx, gy - 0.75), (gx + dx, gy + 0.75)], 0.4)
        for dy in (-0.75, 0.0, 0.75):
            via(gnd, gx + dx, gy + dy, d=0.5)
    # CE and both ACDRV pins are tied to ground under the chip (no input FETs, charging gated by firmware)
    (cex, cey), (a1x, a1y), (a2x, a2y) = P('U9', '13'), P('U9', '11'), P('U9', '10')
    for p in ('13', '11', '10'):
        assert net_of('U9', p).GetNetname() == 'GND'
    track(gnd, B, [(cex, cey), (gx - 3.05, cey), (gx - 2.47, gy)], 0.2)
    track(gnd, B, [(a1x, a1y), (gx - 3.05, a1y), (gx - 2.47, gy + 0.75)], 0.2)
    track(gnd, B, [(a2x, a2y), (gx - 3.05, a2y), (gx - 3.05, a1y)], 0.2)

    # 18. switch nodes straight into the inductor pads east of the chip
    (l1x, l1y), (l2x, l2y) = P('L2', '1'), P('L2', '2')
    assert net_of('L2', '1').GetNetname() == 'CHG_SW1' and l2y < s2y < s1y < l1y + 1.0 and l1x > gx + 2.0
    lw = l1x - 1.75                                           # west edge of both inductor pads
    track(sw2, B, [(s2x, s2y), (lw - 0.3, s2y)], 0.25)
    track(sw2, B, [(lw - 0.3, s2y), (lw + 0.35, l2y + 0.6), (lw + 0.65, l2y)], 0.4)
    track(sw1, B, [(s1x, s1y), (lw - 0.25, s1y)], 0.25)
    track(sw1, B, [(lw - 0.25, s1y), (lw + 0.65, l1y - 0.3)], 0.4)

    # 19. SYS: neck, then a column north to the motor eFuse U6 (its IN bar is fed from the south end)
    colx = gx + 1.18
    track(vsys, B, [(sysx, sysy), (colx - 0.2, sysy), (colx, sysy - 0.2)], 0.25)
    track(vsys, B, [(colx, sysy - 0.2), (colx, 10.8)], 0.6)
    (ux6, uy6) = P('U6', '5')
    track(vsys, B, [(colx, 10.8), (ux6, 10.8 - abs(ux6 - colx)), (ux6, uy6 + 1.0)], 0.3)
    c36x, c36y = P('C36', '1'); assert net_of('C36', '1').GetNetname() == 'VSYS'
    track(vsys, B, [(colx, c36y), (c36x, c36y)], 0.5)
    gvia('C36', 0.0, 0.65)

    # 20. PMID: neck, a column south, then a trunk east above the row of PMID capacitors
    track(pmid, B, [(pmx, pmy), (colx - 0.2, pmy), (colx, pmy + 0.2)], 0.25)
    track(pmid, B, [(colx, pmy + 0.2), (colx, 17.45)], 0.6)
    c32x, c32y = P('C32', '1'); assert net_of('C32', '1').GetNetname() == 'CHG_PMID' and abs(c32x - colx) < 0.1
    track(pmid, B, [(colx, 17.45), (c32x, c32y)], 0.5)
    last = max(P(c, '1')[0] for c in ('C33', 'C34', 'C35'))
    track(pmid, B, [(colx, 17.45), (last, 17.45)], 0.7)
    for c in ('C33', 'C34', 'C35'):
        px, py = P(c, '1'); assert net_of(c, '1').GetNetname() == 'CHG_PMID'
        track(pmid, B, [(px, 17.45), (px, py)], 0.6)
    g33x, g33y = P('C33', '2')
    gx32 = g33x - 0.85                                        # one via between C32 and C33 serves both ground pads
    gvia('C32', gx32 - P('C32', '2')[0], g33y - P('C32', '2')[1])
    gvia('C33', -0.85, 0.0, add_via=False)
    gvia('C34', -0.7, 0.0)
    gvia('C35', -0.7, 0.0)

    # 21. BAT: both pins north to the ship FET's source, then on to the BAT capacitor; SDRV to its gate
    (b1x, b1y), (b2x, _) = P('U9', '22'), P('U9', '23')
    (qsx, qsy), (qgx, qgy), (qdx, qdy) = P('Q1', '2'), P('Q1', '1'), P('Q1', '3')
    assert net_of('Q1', '2').GetNetname() == 'VBAT' and net_of('Q1', '1').GetNetname() == 'CHG_SDRV'
    bx = (b1x + b2x) / 2
    track(vbat, B, [(bx, b1y), (bx, qsy)], 0.55)
    track(vbat, B, [(bx, qsy), (qsx, qsy)], 0.6)
    c39x, c39y = P('C39', '1'); assert net_of('C39', '1').GetNetname() == 'VBAT'
    track(vbat, B, [(qsx, qsy), (qsx, c39y), (c39x, c39y)], 0.5)
    sdx, sdy = P('U9', '24')            # corner pad (anchor at the bend of its L): the leg north of the anchor leaves the chip
    track(net_of('U9', '24'), B, [(sdx, sdy - 0.4), (sdx, sdy - 1.3), (qgx, sdy - 1.3 - abs(qgx - sdx)), (qgx, qgy)], 0.15)
    # pack +: J5 pin 2 (top) to two vias just north of its pad, which land in the ship FET's drain pad
    j5x, j5y = P('J5', '2'); assert net_of('J5', '2').GetNetname() == 'VBAT_PACK' and abs(j5x - qdx) < 0.4
    vx = j5x + 0.2
    track(pack, T, [(vx, j5y - 1.4), (vx, qdy - 0.2)], 0.5)
    track(pack, B, [(vx, qdy + 0.45), (vx, qdy - 0.2), (qdx, qdy)], 0.5)
    via(pack, vx, qdy + 0.45); via(pack, vx, qdy - 0.2)

    # 22. VBUS: both pins south to the 100 nF and two vias into the In2 VBUS_IN finger; VAC1/VAC2 join it by a via
    (v1x, v1y), (v2x, _) = P('U9', '2'), P('U9', '3')
    vbx = (v1x + v2x) / 2
    c31x, c31y = P('C31', '1'); assert net_of('C31', '1').GetNetname() == 'VBUS_IN' and abs(c31x - vbx) < 0.1
    track(vin, B, [(vbx, v1y), (vbx, 19.35)], 0.5)
    via(vin, vbx, 18.1, d=0.5); via(vin, vbx, 19.35, d=0.5)
    gvia('C31', 0.0, -0.65)
    (a2x_, a2y_), (a1x_, a1y_) = P('U9', '8'), P('U9', '9')
    assert net_of('U9', '8').GetNetname() == 'VBUS_IN' and net_of('U9', '9').GetNetname() == 'VBUS_IN'
    track(vin, B, [(a2x_, a2y_ + 0.15), (a2x_ - 0.32, a2y_ + 0.7)], 0.2)
    assert abs(a1x_ - (a2x_ - 0.4)) < 0.05, 'VAC1 anchor'
    track(vin, B, [(a1x_, a2y_ + 0.2), (a2x_ - 0.32, a2y_ + 0.7)], 0.2)            # VAC1's south-reaching leg
    via(vin, a2x_ - 0.32, a2y_ + 0.7, d=0.5)
    # D+ and D- are tied together (reads as a 3.25 A adapter; the ILIM_HIZ divider then sets the real limit)
    (dpx, dpy), (dmx, dmy) = P('U9', '6'), P('U9', '7')
    assert net_of('U9', '6').GetNetname() == 'CHG_DPDM' == net_of('U9', '7').GetNetname()
    track(net_of('U9', '6'), B, [(dpx, dpy + 0.2), (dmx, dmy + 0.2)], 0.2)
    # REGN straight down to its capacitor
    (rgx, rgy), (c40x, c40y) = P('U9', '5'), P('C40', '1')
    assert net_of('C40', '1').GetNetname() == 'CHG_REGN' and abs(rgx - c40x) < 0.45
    track(net_of('U9', '5'), B, [(rgx, rgy), (rgx, c40y - 0.3)], 0.2)
    gvia('C40', -0.675, 0.0)
