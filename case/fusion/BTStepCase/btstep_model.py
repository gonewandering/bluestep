"""BT-Step mechanical model: every dimension and every solid, independent of the CAD program.

Two programs build from this file:
  Fusion    case/fusion/BTStepCase/BTStepCase.py   (the model you open and edit)
  FreeCAD   case/tools/check_model.py              (headless fit check, no Fusion needed)

Axes (mm): origin on the shaft axis at the motor's REAR face, +Z pointing away from the motor.
X and Y are the board's: +X = KiCad +x, +Y = KiCad -y.
USB-C IN (J1) is on the -X side, OUT (J2) on +X, the motor plug J3 and AUX plug J4 on -Y.

`K` below is a small solid-modelling kernel with obox / cyl / union / cut / common.
"""
import math

SQRT2 = math.sqrt(2.0)
K_OFF = 2.0 - SQRT2          # offsetting a chamfered square by t changes its chamfer leg by t * K_OFF

P = dict(
    # ---- motor, 17HS4401 class. Measure yours and adjust.
    motor_w=42.3, motor_len=40.0, motor_chamfer=4.0,
    cap_front=9.0, cap_rear=9.0,
    pilot_d=22.0, pilot_h=2.0,
    shaft_d=5.0, shaft_len=24.0, shaft_flat=0.5, shaft_flat_len=20.0,
    shaft_rear=0.5,                 # how far the shaft end stands out of the rear face
    hole_pitch=31.0,                # M3 through-bolts and front mounting threads
    front_thread_depth=4.5,         # thread left free at the front face for mounting screws
    # 6-pin socket on the motor body (JST S6B-PH-K class: 13.9 mm wide, 4.8 mm high, four of six pins fitted).
    # Its POSITION is typical, not measured: x = centre along the -Y face, z1 = its edge nearest the rear face,
    # out = how far it stands proud of the motor's side, inset = how deep it sits in the end cap.
    socket=dict(x=0.0, w=13.9, h=4.8, z1=-4.0, out=1.0, inset=5.0),
    magnet_d=8.0, magnet_h=2.5,     # diametric, glued to the rear shaft end

    # ---- board, from hardware/kicad (see case/tools/export_pcb_step.py for how these were checked)
    pcb_w=40.0, pcb_t=1.6, pcb_gap=6.0,          # pcb_gap: motor rear face to board underside
    usb_axis_above_pcb=1.63,                      # J1/J2 mouths are flush with the board edge
    j3=dict(x0=-4.45, x1=7.45, mouth_y=-19.2, plug_x0=-3.45, plug_x1=6.45, plug_z0=0.7, plug_z1=5.1, plug_out=2.0),
    c10=dict(x=-7.5, y=-6.2, base=6.6, base_h=1.9, d=6.3, h=5.8),
    c10_h_max=6.1,                  # tallest part on the board: EEH-ZA can, 5.8 +0.3
    led_xy=(12.2, 10.6), btn_xy=(-15.3, 8.2),

    # ---- cover
    wall=0.9, pcb_clear=0.25,       # 20.0 + 0.25 + 0.9 = 21.15: the cover is flush with the motor's sides
    lid_t=1.2, lid_clear=0.3,       # lid thickness; air between the tallest part and the lid
    skirt_gap=0.3,                  # the skirt stops this far short of the motor so the screws clamp the board, not the skirt
    edge_chamfer=0.6,
    # corners: an ear clamps the board at each M3 hole, and the corner above it is left open
    ear_t=2.0, ear_relief=0.5, boss_d=7.0, ear_r=4.3, pocket_r=3.4, screw_clear_d=3.4,
    # openings
    # USB-C: a pocket through the wall for the cable's overmold (12.35 x 6.5 mm is the largest the standard
    # allows) and, behind it, a collar that closes up around the socket's metal shell
    usb_cut_w=12.7, usb_cut_h=6.8,
    usb_shell_w=8.94, usb_shell_h=3.34, usb_collar_gap=0.25, usb_collar_t=1.0, usb_collar_corner_r=1.0,
    j3_window=(-3.8, 6.8, 0.0, 5.6),              # x0, x1, bottom and top above the board's top face
    j4_window=(-10.8, -6.1, 0.0, 3.3),
    led_d=2.4, btn_d=2.2,
    vent_xs=(-2.5, 0.0, 2.5, 5.0), vent_y0=-8.5, vent_y1=-0.5, vent_w=1.2,     # over the TMC5240; () for none

    # ---- anchor points and fasteners
    # 'round' : M3 studs through the motor, each ending in a ROUND, internally threaded M3 standoff that sits in
    #           a bore in the cover's solid corner, flush with the back face. Each leaves an open M3 thread
    #           facing backwards: four anchor points on the NEMA 17 31 mm square.
    # 'hex'   : the same with hex standoffs standing in cut-away corners, where a spanner reaches them.
    # 'screw' : plain M3 socket-head screws in cut-away corners; nothing to bolt onto.
    anchor='round',
    round_od=4.5, bore_clear=0.4,   # round standoff, e.g. RAF M1003-3005-SS: 4.5 mm diameter, 6 mm long, female-female
    standoff_af=5.5, standoff_len=6.0, stud_d=2.9, stud_into_standoff=3.0,
    screw_len=45.0, head_d=5.5, head_h=3.0,
    spacer_od=6.0, spacer_id=3.3,

    # ---- motor cable: a PHR-6 plug at the motor, a PHR-4 plug at J3 and four leads between them.
    # lead_len 51 is JST's shortest ready-crimped lead (ASPHSPH24K51); `hidden` is the part of each end inside
    # its plug. A PHR plug stands 2.0 mm out of a side-entry socket (JST's drawing: 9.6 against 7.6).
    cable=dict(lead_len=51.0, hidden=4.0, wire_d=1.4, plug_w=13.8, plug_h=4.5, plug_out=2.0, bend=2.5),
)

COLOURS = {                         # RGB
    'cover': (238, 122, 36), 'spacer': (236, 234, 224), 'alu': (198, 200, 204), 'stator': (38, 38, 42),
    'steel': (150, 152, 158), 'steel_bright': (216, 218, 222), 'brass': (205, 165, 70), 'magnet': (112, 114, 124), 'rubber': (30, 30, 32),
    'can': (52, 52, 58), 'plug': (240, 238, 230), 'wire': (60, 62, 66),
}


def derived(p):
    d = {}
    d['pcb_top'] = p['pcb_gap'] + p['pcb_t']
    d['z_in'] = d['pcb_top'] + p['c10_h_max'] + p['lid_clear']       # underside of the lid
    d['z_top'] = d['z_in'] + p['lid_t']                               # back face of the cover
    if p['anchor'] == 'round':          # the seat is placed so the standoff ends flush with the back face
        d['ear_top'] = d['z_top'] - p['standoff_len']
    else:
        d['ear_top'] = d['pcb_top'] + p['ear_t']
    d['h_m'] = p['motor_w'] / 2.0
    d['h_p'] = p['pcb_w'] / 2.0
    d['h_i'] = d['h_p'] + p['pcb_clear']
    d['h_o'] = d['h_i'] + p['wall']
    d['c_o'] = p['motor_chamfer'] + (d['h_o'] - d['h_m']) * K_OFF
    d['c_i'] = d['c_o'] - p['wall'] * K_OFF
    s = p['hole_pitch'] / 2.0
    d['holes'] = [(s, s), (-s, s), (-s, -s), (s, -s)]
    d['usb_z'] = d['pcb_top'] + p['usb_axis_above_pcb']
    d['stud_tip'] = -(p['motor_len'] - p['front_thread_depth'])
    if p['anchor'] in ('round', 'hex'):
        d['anchor_top'] = d['ear_top'] + p['standoff_len']
        d['stud_len'] = d['ear_top'] + p['stud_into_standoff'] - d['stud_tip']
    else:
        d['anchor_top'] = d['ear_top'] + p['head_h']
        d['stud_len'] = p['screw_len']
    # motor cable: both plugs point out of the -Y side, so the leads make a loop beside the motor
    j, c, sk = p['j3'], p['cable'], p['socket']
    d['cab_zj'] = d['pcb_top'] + (j['plug_z0'] + j['plug_z1']) / 2.0      # height of the leads at J3
    d['cab_zm'] = sk['z1'] - sk['h'] / 2.0                                # and at the motor's socket
    d['cab_yj'] = -j['mouth_y'] + j['plug_out']                           # plug tails, as distances out in -Y
    d['cab_ym'] = d['h_m'] + sk['out'] + c['plug_out']
    rise = d['cab_zj'] - d['cab_zm']
    y_min = max(d['cab_yj'], d['cab_ym']) + c['bend']                     # the tightest loop that still bends
    d['cab_min_len'] = 2.0 * c['hidden'] + rise + (y_min - d['cab_yj']) + (y_min - d['cab_ym'])
    y_out = (c['lead_len'] - 2.0 * c['hidden'] - rise + d['cab_yj'] + d['cab_ym']) / 2.0
    d['cab_y_out'] = max(y_out, y_min)
    d['cab_reach'] = d['cab_y_out'] + c['wire_d'] / 2.0 - d['h_m']        # how far the loop stands off the side
    d['cab_min_reach'] = y_min + c['wire_d'] / 2.0 - d['h_m']
    return d


def checks(p, d):
    """Dimension checks that need no CAD kernel: (ok, message)."""
    out = []
    over = d['h_o'] - d['h_m']
    out.append((abs(over) < 0.01, f"cover is flush with the motor sides (overhang {over:+.2f} mm per side)"))
    gap = p['pcb_gap'] - 1.5 - (p['shaft_rear'] + p['magnet_h'])
    out.append((0.5 <= gap <= 2.0, f"magnet to MT6701 air gap {gap:.2f} mm (0.5 to 2.0)"))
    proud = d['anchor_top'] - d['z_top']
    free = p['standoff_len'] - p['stud_into_standoff']
    if p['anchor'] == 'round':
        bore_r = (p['round_od'] + p['bore_clear']) / 2.0
        hs = p['hole_pitch'] / 2.0
        floor = d['ear_top'] - d['pcb_top']
        side = d['h_o'] - hs - bore_r
        diag = (2.0 * d['h_o'] - d['c_o'] - 2.0 * hs) / SQRT2 - bore_r
        inner = p['ear_r'] - bore_r
        area = math.pi * ((p['round_od'] / 2.0) ** 2 - (p['screw_clear_d'] / 2.0) ** 2)
        out.append((abs(proud) < 0.01, "round standoffs end flush with the back face"))
        out.append((floor >= 1.2, f"cover floor under each standoff {floor:.2f} mm, clamped between standoff and board"))
        out.append((min(side, diag, inner) >= 1.2,
                    f"print around each standoff: {side:.2f} mm to the sides, {diag:.2f} to the corner face, {inner:.2f} to the inside"))
        out.append((free >= 2.5, f"thread left in each standoff for an anchor screw: {free:.1f} mm"))
        out.append((area >= 5.0, f"standoff bears on {area:.1f} mm2 of the cover: tighten snug, not hard ({100.0 / area:.0f} MPa at 100 N)"))
    elif p['anchor'] == 'hex':
        out.append((0.0 <= proud <= 1.0, f"standoff tops stand {proud:.2f} mm proud of the lid, so a bracket seats on metal"))
        out.append((free >= 2.5, f"thread left in each standoff for an anchor screw: {free:.1f} mm"))
        out.append((p['pocket_r'] * 2 > p['standoff_af'] * 2 / math.sqrt(3) + 0.3, "standoff turns freely in its corner"))
    else:
        out.append((proud < 0, f"screw heads sit {-proud:.2f} mm below the lid"))
        tip = d['ear_top'] - p['screw_len']
        out.append((d['stud_tip'] - 1.0 <= tip <= -(p['motor_len'] - p['cap_front']) - 3.0,
                    f"screw tip at z = {tip:.1f} (wanted {d['stud_tip']:.1f} to {-(p['motor_len'] - p['cap_front']) - 3.0:.1f})"))
    usb_top = d['usb_z'] + p['usb_cut_h'] / 2.0
    out.append((usb_top < d['z_in'] - 0.8, f"USB pocket leaves {d['z_in'] - usb_top:.2f} mm of wall under the lid"))
    out.append((p['usb_cut_w'] / 2.0 + 1.0 < p['hole_pitch'] / 2.0 - p['ear_r'] - 0.5, "USB collar clear of the corner blocks"))
    seat = d['h_i'] - d['h_p']
    out.append((seat <= 0.6, f"cable overmold stops {seat + 0.03:.2f} mm in front of the socket mouth, so the plug seats fully"))
    below = d['usb_z'] - p['pcb_gap']
    out.append((below >= 3.2, f"pocket takes an overmold up to {2 * min(below, p['usb_cut_h'] / 2.0):.1f} mm thick"))
    sk, c = p['socket'], p['cable']
    out.append((sk['z1'] - sk['h'] >= -p['cap_rear'] and sk['z1'] <= -1.0,
                f"motor socket sits within the rear end cap (z {sk['z1'] - sk['h']:.1f} to {sk['z1']:.1f})"))
    out.append((d['cab_zm'] + c['plug_h'] / 2.0 < p['skirt_gap'], "motor plug stays below the cover's skirt"))
    out.append((c['lead_len'] >= d['cab_min_len'] - 0.01,
                f"motor cable: {c['lead_len']:.0f} mm leads loop {d['cab_reach']:.1f} mm out from the motor's side "
                f"(shortest lead that makes the bend: {d['cab_min_len']:.0f} mm, {d['cab_min_reach']:.1f} mm out)"))
    if p['anchor'] != 'round':
        out.append((p['ear_r'] - p['pocket_r'] >= 0.8, f"wall around each open corner {p['ear_r'] - p['pocket_r']:.2f} mm"))
        out.append((p['ear_t'] - p['ear_relief'] >= 1.4, f"ear plate {p['ear_t'] - p['ear_relief']:.2f} mm thick"))
    return out


# ------------------------------------------------------------------------------------------ shapes
def box(K, x0, y0, z0, x1, y1, z1):
    return K.obox(((x0 + x1) / 2.0, (y0 + y1) / 2.0, (z0 + z1) / 2.0), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0),
                  abs(x1 - x0), abs(y1 - y0), abs(z1 - z0))


def zcyl(K, x, y, z0, z1, r):
    return K.cyl((x, y, z0), (x, y, z1), r)


def octagon(K, h, c, z0, z1):
    """Square prism of half-size h with 45-degree corner chamfers of leg c."""
    a = box(K, -h, -h, z0, h, h, z1)
    w = (2.0 * h - c) / SQRT2
    r = 1.0 / SQRT2
    b = K.obox((0.0, 0.0, (z0 + z1) / 2.0), (r, r, 0.0), (-r, r, 0.0), 2.0 * w, 2.0 * w, z1 - z0)
    return K.common(a, b)


def hexprism(K, x, y, z0, z1, af):
    s = None
    for ang in (0.0, 60.0, 120.0):
        c, sn = math.cos(math.radians(ang)), math.sin(math.radians(ang))
        b = K.obox((x, y, (z0 + z1) / 2.0), (c, sn, 0.0), (-sn, c, 0.0), 2.0 * af, af, z1 - z0)
        s = b if s is None else K.common(s, b)
    return s


def tube(K, x, y, z0, z1, ro, ri):
    return K.cut(zcyl(K, x, y, z0, z1, ro), zcyl(K, x, y, z0 - 1.0, z1 + 1.0, ri))


def corner_block(K, hx, hy, r, z0, z1, reach):
    """Everything outward of a hole: a square reaching past the outer walls with its inner corner rounded to r."""
    sx = 1.0 if hx > 0 else -1.0
    sy = 1.0 if hy > 0 else -1.0
    s = zcyl(K, hx, hy, z0, z1, r)
    s = K.union(s, box(K, hx, hy - sy * r, z0, sx * reach, sy * reach, z1))
    s = K.union(s, box(K, hx - sx * r, hy, z0, sx * reach, sy * reach, z1))
    return s


def _unit(v):
    n = math.sqrt(sum(c * c for c in v))
    return tuple(c / n for c in v)


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def beyond_plane(K, p0, n, size=140.0):
    """A big block covering the side of the plane through p0 that n points to."""
    n = _unit(n)
    ex = _unit(_cross(n, (0.0, 0.0, 1.0)) if abs(n[2]) < 0.9 else _cross(n, (1.0, 0.0, 0.0)))
    ey = _cross(n, ex)
    c = tuple(p0[i] + n[i] * size / 2.0 for i in range(3))
    return K.obox(c, ex, ey, size, size, size)


# ------------------------------------------------------------------------------------------ printed parts
def cover(K, p, d):
    pt, zi, zt, et = d['pcb_top'], d['z_in'], d['z_top'], d['ear_top']
    ho, hi = d['h_o'], d['h_i']
    reach = ho + 3.0

    s = octagon(K, ho, d['c_o'], p['skirt_gap'], zt)

    # hollow: everything inside the walls below the lid, except the four corner ears
    cav = octagon(K, hi, d['c_i'], -1.0, zi)
    for hx, hy in d['holes']:
        cav = K.cut(cav, corner_block(K, hx, hy, p['ear_r'], pt + p['ear_relief'], zi + 1.0, reach))
        cav = K.cut(cav, zcyl(K, hx, hy, pt, pt + p['ear_relief'] + 0.5, p['boss_d'] / 2.0))      # seat on the board
    s = K.cut(s, cav)

    # corners: either solid with a bore for a round standoff, or cut away above the ear
    for hx, hy in d['holes']:
        if p['anchor'] == 'round':
            s = K.cut(s, zcyl(K, hx, hy, et, zt + 1.0, (p['round_od'] + p['bore_clear']) / 2.0))
        else:
            s = K.cut(s, corner_block(K, hx, hy, p['pocket_r'], et, zt + 1.0, reach))
        s = K.cut(s, zcyl(K, hx, hy, pt - 1.0, et + 1.0, p['screw_clear_d'] / 2.0))

    # USB-C, each X wall: the wall gets a pocket the cable's overmold drops into, and a collar on the inside
    # of the wall closes the rest of the opening down to the socket's own shell
    r = p['usb_cut_h'] / 2.0
    a = p['usb_cut_w'] / 2.0 - r
    zu = d['usb_z']
    hw = p['usb_shell_w'] / 2.0 + p['usb_collar_gap']            # collar hole: half width, top, corner radius
    top = pt + p['usb_shell_h'] + p['usb_collar_gap']
    rc = p['usb_collar_corner_r']
    half = p['usb_cut_w'] / 2.0 + 1.0
    for sx in (1.0, -1.0):
        # collar: a plate from just above the board up to the lid, joined to the wall and the lid
        s = K.union(s, box(K, sx * (hi - p['usb_collar_t']), -half, pt + 0.1, sx * (hi + 0.2), half, zi + 0.2))
        # pocket for the overmold: through the wall only, and no lower than the board's underside
        x0, x1 = sx * hi, sx * (ho + 1.0)
        slot = box(K, x0, -a, zu - r, x1, a, zu + r)
        for yy in (-a, a):
            slot = K.union(slot, K.cyl((x0, yy, zu), (x1, yy, zu), r))
        slot = K.common(slot, box(K, x0, -30.0, p['pcb_gap'], x1, 30.0, 60.0))
        s = K.cut(s, slot)
        # hole in the collar for the socket: an upside-down U that slides down over the shell
        xa0, xa1 = sx * (hi - p['usb_collar_t'] - 1.0), sx * (hi + 0.3)
        hole = box(K, xa0, -hw, pt - 1.0, xa1, hw, top - rc)
        hole = K.union(hole, box(K, xa0, -(hw - rc), top - rc - 0.1, xa1, hw - rc, top))
        for yy in (-(hw - rc), hw - rc):
            hole = K.union(hole, K.cyl((xa0, yy, top - rc), (xa1, yy, top - rc), rc))
        s = K.cut(s, hole)

    # plug windows in the -Y wall: motor (J3) and AUX (J4)
    for x0, x1, zb, ztop in (p['j3_window'], p['j4_window']):
        s = K.cut(s, box(K, x0, -(ho + 1.0), pt + zb, x1, -(hi - 1.0), pt + ztop))

    # lid: status LED window, button pin-hole, vent slots over the driver
    s = K.cut(s, zcyl(K, p['led_xy'][0], p['led_xy'][1], zi - 1.0, zt + 1.0, p['led_d'] / 2.0))
    s = K.cut(s, zcyl(K, p['btn_xy'][0], p['btn_xy'][1], zi - 1.0, zt + 1.0, p['btn_d'] / 2.0))
    for vx in p['vent_xs']:
        s = K.cut(s, box(K, vx - p['vent_w'] / 2.0, p['vent_y0'], zi - 1.0, vx + p['vent_w'] / 2.0, p['vent_y1'], zt + 1.0))

    # soften the outer edges of the back face
    ch = p['edge_chamfer']
    if ch > 0:
        for ux, uy in ((1.0, 0.0), (-1.0, 0.0), (0.0, 1.0), (0.0, -1.0)):
            s = K.cut(s, beyond_plane(K, (ux * (ho - ch), uy * (ho - ch), zt), (ux, uy, 1.0)))
        if p['anchor'] == 'round':          # the corner faces too, now that the corners are solid
            r = 1.0 / SQRT2
            dd = (2.0 * ho - d['c_o']) / SQRT2 - ch
            for sx, sy in ((1.0, 1.0), (-1.0, 1.0), (-1.0, -1.0), (1.0, -1.0)):
                s = K.cut(s, beyond_plane(K, (sx * r * dd, sy * r * dd, zt), (sx * r, sy * r, 1.0)))
    return s


def spacer(K, p, hx, hy):
    return tube(K, hx, hy, 0.0, p['pcb_gap'], p['spacer_od'] / 2.0, p['spacer_id'] / 2.0)


# ------------------------------------------------------------------------------------------ reference parts
def stepper(K, p, d):
    """Returns [(name, colour, solid)]."""
    L, hm, c = p['motor_len'], d['h_m'], p['motor_chamfer']
    zf = -L
    rear = octagon(K, hm, c, -p['cap_rear'], 0.0)
    stator = octagon(K, hm - 0.2, c, zf + p['cap_front'], -p['cap_rear'])
    front = octagon(K, hm, c, zf, zf + p['cap_front'])
    front = K.union(front, zcyl(K, 0.0, 0.0, zf - p['pilot_h'], zf + 1.0, p['pilot_d'] / 2.0))
    sk = p['socket']                  # the 6-pin socket sits in a pocket in the -Y side of the rear end cap
    sx0, sx1 = sk['x'] - sk['w'] / 2.0, sk['x'] + sk['w'] / 2.0
    sz0, sz1 = sk['z1'] - sk['h'], sk['z1']
    rear = K.cut(rear, box(K, sx0, -hm - 1.0, sz0, sx1, -hm + sk['inset'], sz1))
    if sz0 < -p['cap_rear']:
        stator = K.cut(stator, box(K, sx0, -hm - 1.0, sz0, sx1, -hm + sk['inset'], sz1))
    bodies = []
    for name, col, s in (('Rear end cap', 'alu', rear), ('Stator', 'stator', stator), ('Front end cap', 'alu', front)):
        s = K.cut(s, zcyl(K, 0.0, 0.0, zf - 10.0, 10.0, p['shaft_d'] / 2.0 + 0.15))
        for hx, hy in d['holes']:
            s = K.cut(s, zcyl(K, hx, hy, zf - 10.0, 10.0, 1.6))
        bodies.append((name, col, s))
    shaft = zcyl(K, 0.0, 0.0, zf - p['shaft_len'], p['shaft_rear'], p['shaft_d'] / 2.0)
    z_end = zf - p['shaft_len']
    shaft = K.cut(shaft, box(K, p['shaft_d'] / 2.0 - p['shaft_flat'], -10.0, z_end - 1.0, 10.0, 10.0, z_end + p['shaft_flat_len']))
    bodies.append(('Shaft', 'steel', shaft))
    bodies.append(('Socket (6-pin JST PH)', 'plug', box(K, sx0, -hm - sk['out'], sz0, sx1, -hm + sk['inset'], sz1)))
    return bodies


def magnet(K, p):
    return zcyl(K, 0.0, 0.0, p['shaft_rear'], p['shaft_rear'] + p['magnet_h'], p['magnet_d'] / 2.0)


def c10_can(K, p, d):
    c, pt = p['c10'], d['pcb_top']
    b = box(K, c['x'] - c['base'] / 2.0, c['y'] - c['base'] / 2.0, pt, c['x'] + c['base'] / 2.0, c['y'] + c['base'] / 2.0, pt + c['base_h'])
    return K.union(b, zcyl(K, c['x'], c['y'], pt + 0.2, pt + c['h'], c['d'] / 2.0))


def fasteners(K, p, d):
    """Returns [(name, colour, solid)] for the four corners."""
    out = []
    et = d['ear_top']
    for i, (hx, hy) in enumerate(d['holes'], 1):
        if p['anchor'] in ('round', 'hex'):
            out.append((f'M3 stud {i}', 'steel', zcyl(K, hx, hy, d['stud_tip'], et + p['stud_into_standoff'], p['stud_d'] / 2.0)))
            if p['anchor'] == 'round':
                nut = tube(K, hx, hy, et, et + p['standoff_len'], p['round_od'] / 2.0, 1.5)
                out.append((f'M3 round standoff {i} (anchor)', 'steel_bright', nut))
            else:
                nut = hexprism(K, hx, hy, et, et + p['standoff_len'], p['standoff_af'])
                nut = K.cut(nut, zcyl(K, hx, hy, et - 1.0, et + p['standoff_len'] + 1.0, 1.5))
                out.append((f'M3 hex standoff {i} (anchor)', 'brass', nut))
        else:
            s = zcyl(K, hx, hy, et - p['screw_len'], et + 0.5, p['stud_d'] / 2.0)
            s = K.union(s, zcyl(K, hx, hy, et, et + p['head_h'], p['head_d'] / 2.0))
            s = K.cut(s, hexprism(K, hx, hy, et + p['head_h'] - 1.8, et + p['head_h'] + 1.0, 2.5))
            out.append((f'M3 x {p["screw_len"]:.0f} screw {i}', 'steel', s))
    return out


def motor_cable(K, p, d):
    """The jumper between the motor's socket and J3: the part of each plug that shows, and four leads.
    Both plugs point out of the -Y side, so each lead runs out of the motor plug, up, and back into J3."""
    j, c, sk, pt = p['j3'], p['cable'], p['socket'], d['pcb_top']
    yj, ym, yo, zj, zm = d['cab_yj'], d['cab_ym'], d['cab_y_out'], d['cab_zj'], d['cab_zm']
    plug_j = box(K, j['plug_x0'], -yj, pt + j['plug_z0'], j['plug_x1'], j['mouth_y'] - 0.05, pt + j['plug_z1'])
    mouth = d['h_m'] + sk['out']
    plug_m = box(K, sk['x'] - c['plug_w'] / 2.0, -ym, zm - c['plug_h'] / 2.0,
                 sk['x'] + c['plug_w'] / 2.0, -(mouth + 0.05), zm + c['plug_h'] / 2.0)
    out = [('Plug at J3 (PHR-4)', 'plug', plug_j), ('Plug at motor (PHR-6)', 'plug', plug_m)]
    xc = (j['plug_x0'] + j['plug_x1']) / 2.0
    r = c['wire_d'] / 2.0
    # socket pins 1, 3, 4 and 6 are fitted; J3 has four pins in a row
    for i, (dm, dj) in enumerate(zip((-5.0, -1.0, 1.0, 5.0), (-3.0, -1.0, 1.0, 3.0)), 1):
        xm, xj = sk['x'] + dm, xc + dj
        ux, uz = xj - xm, zj - zm
        n = math.hypot(ux, uz)
        ux, uz = ux / n * 0.3 * r, uz / n * 0.3 * r         # the riser runs a little past each corner
        w = K.cyl((xm, -(ym - 0.2), zm), (xm, -(yo + 0.6 * r), zm), r)
        w = K.union(w, K.cyl((xm - ux, -yo, zm - uz), (xj + ux, -yo, zj + uz), r))
        w = K.union(w, K.cyl((xj, -(yo + 0.6 * r), zj), (xj, -(yj - 0.2), zj), r))
        out.append((f'Lead {i}', 'wire', w))
    return out


def parts(K, p=None):
    """Everything except the board's STEP file: [dict(comp, name, colour, solid, printed)]."""
    p = p or P
    d = derived(p)
    out = []

    def add(comp, name, colour, solid, printed=False):
        out.append(dict(comp=comp, name=name, colour=colour, solid=solid, printed=printed))

    for name, col, s in stepper(K, p, d):
        add('Stepper (17HS4401S)', name, col, s)
    add('Encoder magnet', 'Magnet 8 x 2.5', 'magnet', magnet(K, p))
    add('PCB', 'C10 47uF (EEH-ZA, 5.8 mm)', 'can', c10_can(K, p, d))
    add('Cover', 'Cover', 'cover', cover(K, p, d), printed=True)
    for i, (hx, hy) in enumerate(d['holes'], 1):
        add('Spacers', f'Spacer {i}', 'spacer', spacer(K, p, hx, hy), printed=True)
    for name, col, s in fasteners(K, p, d):
        add('Fasteners', name, col, s)
    for name, col, s in motor_cable(K, p, d):
        add('Motor cable', name, col, s)
    return out


def summary(p=None):
    p = p or P
    d = derived(p)
    lines = [
        f"cover {2 * d['h_o']:.1f} x {2 * d['h_o']:.1f} mm, motor {p['motor_w']:.1f} mm: flush sides",
        f"back face at z = {d['z_top']:.1f} mm behind the motor (anchors at {d['anchor_top']:.1f})",
        f"overall length {p['motor_len'] + d['anchor_top']:.1f} mm without the shaft, was {p['motor_len']:.1f}",
        f"board underside at z = {p['pcb_gap']:.1f}, top at {d['pcb_top']:.1f}, lid underside at {d['z_in']:.1f}",
        f"anchor style '{p['anchor']}': " + (
            f"M3 stud {d['stud_len']:.1f} mm long + round M3 standoff {p['round_od']:.1f} x {p['standoff_len']:.0f} mm, flush in the cover"
            if p['anchor'] == 'round' else
            f"M3 stud {d['stud_len']:.1f} mm long + M3 x {p['standoff_len']:.0f} hex standoff" if p['anchor'] == 'hex' else
            f"M3 x {p['screw_len']:.0f} socket-head screw"),
        f"motor cable: PHR-6 to PHR-4, {p['cable']['lead_len']:.0f} mm leads, looping {d['cab_reach']:.1f} mm out from the motor's side",
    ]
    return lines


if __name__ == '__main__':
    for line in summary():
        print(line)
    for ok, m in checks(P, derived(P)):
        print(('PASS ' if ok else 'FAIL ') + m)
