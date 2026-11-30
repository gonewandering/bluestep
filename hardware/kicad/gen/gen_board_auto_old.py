#!/usr/bin/env python3
"""Build hardware/kicad/bt-step.kicad_pcb: outline, mounting holes, footprints, nets and placement.

Run with KiCad's bundled Python (it provides the pcbnew module):
  /Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/3.9/bin/python3 \
      hardware/kicad/gen/gen_board.py

Input: gen/netlist.json (written from gen_schematic.py). Coordinates below are mm relative to the
board centre (= motor shaft axis), KiCad orientation: +x right, +y down, viewed from the top.
Case mapping: USB IN on the left edge (case -X), USB OUT on the right (case +X), motor and AUX
connectors on the bottom edge (case -Y).
"""
import json
import math
import os
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
KDIR = os.path.dirname(HERE)
OUT = os.environ.get('BTSTEP_PCB', os.path.join(KDIR, 'bt-step.kicad_pcb'))
KSHARE = '/Applications/KiCad/KiCad.app/Contents/SharedSupport/footprints'
FP_LIBS = {
    'btstep': os.path.join(KDIR, 'lib', 'btstep.pretty'),
    'Resistor_SMD': os.path.join(KSHARE, 'Resistor_SMD.pretty'),
    'Capacitor_SMD': os.path.join(KSHARE, 'Capacitor_SMD.pretty'),
    'MountingHole': os.path.join(KSHARE, 'MountingHole.pretty'),
}

CX, CY = 100.0, 100.0          # board centre on the KiCad canvas
HALF, CHAMFER = 20.0, 3.33     # 40 x 40 board with 45-degree corner chamfers (matches case script)
HOLE = 15.5                    # M3 holes on 31 mm pitch
KEEP_TOP, KEEP_BOT = 3.6, 3.35 # case boss (D6.5) / printed spacer (D6) keep-out radii
EDGE_INSET = 0.4
GAP = float(os.environ.get('BTSTEP_GAP', '0.4'))   # extra spacing between courtyards

mm = pcbnew.FromMM
POWER = {'GND', '+3V3', 'VBUS_IN', 'VMOT', 'VBUS_OUT'}

# --------------------------------------------------------------------------- fixed placement
# ref: (side, x, y, rotation_deg)
FIXED = {
    # top side
    'U1': ('T', 0.0, -11.6, 0),        # ESP32-S3-MINI-1U
    'J1': ('T', -14.9, 0.0, 270),      # USB-C IN, mouth to the left edge
    'J2': ('T', 14.9, 0.0, 90),        # USB-C OUT, mouth to the right edge
    'J3': ('T', 1.5, 14.9, 180),       # motor JST-PH, mouth to the bottom edge (tabs 0.3 mm inside edge)
    'J4': ('T', -8.45, 16.9, 0),       # AUX JST-SH, mouth to the bottom edge (tabs 0.3 mm inside edge)
    'U2': ('T', 2.5, 4.5, 180),        # TMC5240, power/motor side facing J3
    'C10': ('T', -6.6, 5.9, 90),       # 47 uF bulk
    'SW1': ('T', -7.8, -1.9, 0),       # BOOT / pair button (lid pin-hole)
    'LED1': ('T', 9.3, -2.3, 0),       # RGB status LED (lid light pipe)
    # bottom side
    'U3': ('B', 0.0, 0.0, 90),         # MT6701, centred on the shaft axis (rotated to clear TMC5240 thermal vias)
    'U8': ('B', -9.7, 0.2, 90),        # USBLC6 next to J1 data pins
    'U4': ('B', -9.6, -3.4, 0),        # CH224Q next to J1 CC pins (VBUS_IN half of In2)
    'D1': ('B', -6.8, -14.6, 0),       # VBUS_IN TVS (VBUS_IN half of In2)
    'U5': ('B', -9.8, -7.8, 0),        # TPS62933 buck
    'L1': ('B', -5.0, -8.6, 180),      # 4.7 uH (switch-node pad toward U5)
    'U6': ('B', 7.2, 4.4, 0),          # VMOT eFuse
    'D2': ('B', 8.0, 10.9, 0),         # VMOT TVS
    'U7': ('B', 8.6, -7.0, 0),         # OUT eFuse (IN bar clear of the ESP32 pad column above)
}

# Via-in-pad: (ref, pad numbers, offset grid in mm applied in x and y around each pad centre)
VIA_IN_PAD = [
    ('U1', ('61', '62', '63', '64', '65'), (0.0,)),   # ESP32 centre + corner GND pads
    ('U2', ('33',), (-1.0, 0.0, 1.0)),               # TMC5240 exposed pad: 3 x 3 thermal vias
    ('U4', ('11',), (0.0,)),                          # CH224Q exposed pad
]

# Passives placed on the top side; everything else goes on the bottom.
TOP_PASSIVES = {'C12', 'C13', 'C14', 'C15', 'R16', 'C21', 'C22', 'R27', 'C23',
                'R17', 'R21', 'R22', 'R23', 'R24', 'R29', 'R30', 'R31', 'R2', 'R3'}
TOP_PASSIVES |= set(filter(None, os.environ.get('BTSTEP_EXTRA_TOP', '').split(',')))

# Manual targets for parts whose nets alone don't say where they belong (decoupling etc.)
# ref: (ref, pad) to sit next to, or (x, y)
TARGETS = {
    'C1': ('U4', '1'), 'C3': ('U5', '3'), 'C4': ('U5', '3'), 'C7': ('L1', '2'), 'C8': ('L1', '2'),
    'C13': ('U2', '5'), 'C16': (1.2, 4.2), 'C18': (1.2, 6.6), 'C17': (3.8, 4.2), 'C19': (3.8, 6.6),   # VS caps under U2
    'C20': ('U3', '1'), 'C21': ('U1', '3'), 'C22': ('U1', '3'), 'C25': ('J2', 'A4B9'), 'R41': ('U7', '6'),
    'R5': ('U1', '5'), 'R6': ('U1', '5'), 'C2': ('U1', '5'), 'R14': ('U6', '6'),
    'R16': (4.6, 0.7),   # IREF resistor right above TMC5240 pin 1
}


def octagon(h, c):
    return [(h - c, -h), (h, -h + c), (h, h - c), (h - c, h), (-h + c, h), (-h, h - c), (-h, -h + c), (-h + c, -h)]


def inside_octagon(x, y, h, c):
    return abs(x) <= h and abs(y) <= h and abs(x) + abs(y) <= 2 * h - c


def load_fp(fpid):
    nick, name = fpid.split(':', 1)
    fp = pcbnew.FootprintLoad(FP_LIBS[nick], name)
    if fp is None:
        raise RuntimeError(f'footprint {fpid} not found')
    fp.SetFPID(pcbnew.LIB_ID(nick, name))
    return fp


def place(fp, side, x, y, rot):
    fp.SetPosition(pcbnew.VECTOR2I(mm(CX + x), mm(CY + y)))
    fp.SetOrientationDegrees(rot)
    if side == 'B' and fp.GetLayer() != pcbnew.B_Cu:
        fp.SetLayerAndFlip(pcbnew.B_Cu)
    elif side == 'T' and fp.GetLayer() != pcbnew.F_Cu:
        fp.SetLayerAndFlip(pcbnew.F_Cu)


def rect_of(fp):
    """Footprint extent (courtyard + pads + graphics, no text) in board-relative mm."""
    bb = fp.GetBoundingBox(False)
    for p in fp.Pads():
        bb.Merge(p.GetBoundingBox())
    x0, y0 = pcbnew.ToMM(bb.GetX()) - CX, pcbnew.ToMM(bb.GetY()) - CY
    return (x0, y0, x0 + pcbnew.ToMM(bb.GetWidth()), y0 + pcbnew.ToMM(bb.GetHeight()))


def pad_xy(fp, num):
    for p in fp.Pads():
        if p.GetNumber() == num:
            v = p.GetPosition()
            return pcbnew.ToMM(v.x) - CX, pcbnew.ToMM(v.y) - CY
    raise KeyError(f'{fp.GetReference()} pad {num}')


def overlaps(a, b, gap=GAP):
    return not (a[2] + gap <= b[0] or b[2] + gap <= a[0] or a[3] + gap <= b[1] or b[3] + gap <= a[1])


def rect_hits_circle(r, cx, cy, rad):
    nx = min(max(cx, r[0]), r[2])
    ny = min(max(cy, r[1]), r[3])
    return (nx - cx) ** 2 + (ny - cy) ** 2 < rad ** 2


class Placer:
    def __init__(self):
        self.rects = {'T': [], 'B': []}
        self.circles = {'T': [], 'B': []}
        self.rects['T'].append(((-2.0, 7.1, 6.2, 10.0), 'motor-trace keep-out'))
        for sx in (-1, 1):
            for sy in (-1, 1):
                self.circles['T'].append((sx * HOLE, sy * HOLE, KEEP_TOP))
                self.circles['B'].append((sx * HOLE, sy * HOLE, KEEP_BOT))

    def occupy(self, fp, side, ref):
        self.rects[side].append((rect_of(fp), ref))
        for p in fp.Pads():   # through-hole pads block both sides
            if p.GetAttribute() in (pcbnew.PAD_ATTRIB_PTH, pcbnew.PAD_ATTRIB_NPTH):
                v = p.GetPosition()
                rad = pcbnew.ToMM(max(p.GetSize().x, p.GetSize().y, p.GetDrillSize().x)) / 2 + 0.3
                other = 'B' if side == 'T' else 'T'
                self.circles[other].append((pcbnew.ToMM(v.x) - CX, pcbnew.ToMM(v.y) - CY, rad))

    def legal(self, r, side):
        h = HALF - EDGE_INSET
        if not all(inside_octagon(x, y, h, CHAMFER) for x, y in ((r[0], r[1]), (r[2], r[1]), (r[0], r[3]), (r[2], r[3]))):
            return False
        if any(overlaps(r, o) for o, _ in self.rects[side]):
            return False
        return not any(rect_hits_circle(r, cx, cy, rad) for cx, cy, rad in self.circles[side])

    def find(self, fp, side, tx, ty, max_r=14.0, step=0.2):
        cands = []
        n = int(max_r / step)
        for i in range(-n, n + 1):
            for j in range(-n, n + 1):
                d2 = (i * i + j * j) * step * step
                if d2 <= max_r * max_r:
                    cands.append((d2, tx + i * step, ty + j * step))
        cands.sort()
        for _, x, y in cands:
            for rot in (0, 90):
                place(fp, side, x, y, rot)
                if self.legal(rect_of(fp), side):
                    return x, y, rot
        return None


def main():
    nl = json.load(open(os.path.join(HERE, 'netlist.json')))
    padnet = {}
    for net, nodes in nl['nets'].items():
        for ref, pin in nodes:
            padnet[(ref, pin)] = net

    board = pcbnew.BOARD()
    board.SetCopperLayerCount(4)
    bds = board.GetDesignSettings()
    bds.m_TrackMinWidth = mm(0.127)
    bds.m_MinClearance = mm(0.127)
    bds.m_ViasMinSize = mm(0.45)
    bds.m_MinThroughDrill = mm(0.25)
    bds.m_CopperEdgeClearance = mm(0.3)

    # nets
    netitems = {}
    for name in sorted(nl['nets']):
        ni = pcbnew.NETINFO_ITEM(board, name)
        board.Add(ni)
        netitems[name] = ni

    # outline
    pts = octagon(HALF, CHAMFER)
    for i in range(len(pts)):
        (x0, y0), (x1, y1) = pts[i], pts[(i + 1) % len(pts)]
        seg = pcbnew.PCB_SHAPE(board)
        seg.SetShape(pcbnew.SHAPE_T_SEGMENT)
        seg.SetLayer(pcbnew.Edge_Cuts)
        seg.SetWidth(mm(0.1))
        seg.SetStart(pcbnew.VECTOR2I(mm(CX + x0), mm(CY + y0)))
        seg.SetEnd(pcbnew.VECTOR2I(mm(CX + x1), mm(CY + y1)))
        board.Add(seg)

    placer = Placer()

    # mounting holes
    for i, (sx, sy) in enumerate(((-1, -1), (1, -1), (1, 1), (-1, 1)), start=1):
        h = load_fp('MountingHole:MountingHole_3.2mm_M3')
        h.SetReference(f'H{i}')
        h.SetValue('M3')
        board.Add(h)
        place(h, 'T', sx * HOLE, sy * HOLE, 0)

    fps = {}
    for p in nl['parts']:
        fp = load_fp(p['footprint'])
        fp.SetReference(p['ref'])
        fp.SetValue(p['value'])
        board.Add(fp)
        for pad in fp.Pads():
            net = padnet.get((p['ref'], pad.GetNumber()))
            if net:
                pad.SetNet(netitems[net])
            if p['footprint'].startswith('btstep:USB-C'):
                # the HRO footprint's GND and VBUS pads are 0.1 mm apart by design (JLC 4-layer min is 0.09 mm)
                pad.SetLocalClearance(mm(0.09))
                if pad.GetAttribute() == pcbnew.PAD_ATTRIB_PTH and not pad.GetNumber():
                    pad.SetAttribute(pcbnew.PAD_ATTRIB_NPTH)   # alignment pegs: plain holes, no copper
        # reference designators to the fab layer: keeps the tiny board's silkscreen readable
        ref = fp.Reference()
        ref.SetLayer(pcbnew.B_Fab if fp.GetLayer() == pcbnew.B_Cu else pcbnew.F_Fab)
        fps[p['ref']] = fp

    # fixed parts
    for ref, (side, x, y, rot) in FIXED.items():
        place(fps[ref], side, x, y, rot)
    # edge connectors: pull inward until every pad is >= 0.35 mm inside the bottom edge (JLC copper-to-edge)
    for ref in ('J3', 'J4'):
        f = fps[ref]
        ymax = max(pcbnew.ToMM(p.GetBoundingBox().GetBottom()) - CY for p in f.Pads())
        if ymax > HALF - 0.35:
            side, x, y, rot = FIXED[ref]
            FIXED[ref] = (side, x, y - (ymax - (HALF - 0.35)), rot)
            place(f, *FIXED[ref])
            print(f'{ref} moved in to y={FIXED[ref][2]:.2f} (pad edge was {ymax:.2f})')
    for ref, (side, *_rest) in FIXED.items():
        r = rect_of(fps[ref])
        if not placer.legal(r, side) and ref not in ('J1', 'J2', 'J3', 'J4'):
            clash = [o for o, oref in placer.rects[side] if overlaps(r, o)]
            print(f'WARNING fixed {ref} not legal at {r} (clashes {clash})')
        placer.occupy(fps[ref], side, ref)

    # passives: target = manual, else centroid of fixed-part pads on their signal nets
    fixed_refs = set(FIXED)
    todo = [p['ref'] for p in nl['parts'] if p['ref'] not in FIXED]

    def target(ref):
        if ref in TARGETS:
            t = TARGETS[ref]
            return pad_xy(fps[t[0]], t[1]) if isinstance(t[0], str) else t
        pts = []
        for pad in fps[ref].Pads():
            net = padnet.get((ref, pad.GetNumber()))
            if not net or net in POWER:
                continue
            for oref, opin in nl['nets'][net]:
                if oref in fixed_refs:
                    pts.append(pad_xy(fps[oref], opin))
        if not pts:
            raise RuntimeError(f'no target for {ref}; add it to TARGETS')
        # parts that touch the ESP32 go next to its pin: the underside below the module is empty
        esp = [pad_xy(fps['U1'], opin) for pad in fps[ref].Pads()
               for oref, opin in nl['nets'].get(padnet.get((ref, pad.GetNumber()), ''), [])
               if oref == 'U1' and padnet.get((ref, pad.GetNumber())) not in POWER]
        if esp:
            return esp[0]
        return sum(p[0] for p in pts) / len(pts), sum(p[1] for p in pts) / len(pts)

    # via-in-pad for pads that can't escape any other way (centre/exposed pads), locked so the router keeps them.
    # They pierce the board, so they are keep-outs for parts on both sides.
    def add_via(x, y, net):
        v = pcbnew.PCB_VIA(board)
        v.SetPosition(pcbnew.VECTOR2I(mm(CX + x), mm(CY + y)))
        v.SetViaType(pcbnew.VIATYPE_THROUGH)
        v.SetWidth(mm(0.6))
        v.SetDrill(mm(0.3))
        v.SetNet(net)
        v.SetLocked(True)
        board.Add(v)
        for s in ('T', 'B'):
            placer.circles[s].append((x, y, 0.3 + GAP + 0.1))

    n_vias = 0
    for ref, pad_nums, grid in VIA_IN_PAD:
        for pad in fps[ref].Pads():
            if pad.GetNumber() not in pad_nums:
                continue
            px, py = pcbnew.ToMM(pad.GetPosition().x) - CX, pcbnew.ToMM(pad.GetPosition().y) - CY
            for dx in grid:
                for dy in grid:
                    add_via(px + dx, py + dy, pad.GetNet())
                    n_vias += 1
    print(f'via-in-pad: {n_vias} vias')

    # ---- pre-routes: locked copper for pins the autorouter can't enter (fine pitch / bar pads)
    def add_track(net, layer, pts, w, side):
        for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
            t = pcbnew.PCB_TRACK(board)
            t.SetStart(pcbnew.VECTOR2I(mm(CX + x0), mm(CY + y0)))
            t.SetEnd(pcbnew.VECTOR2I(mm(CX + x1), mm(CY + y1)))
            t.SetLayer(layer)
            t.SetWidth(mm(w))
            t.SetNet(net)
            t.SetLocked(True)
            board.Add(t)
            m = w / 2 + GAP
            placer.rects[side].append(((min(x0, x1) - m, min(y0, y1) - m, max(x0, x1) + m, max(y0, y1) + m), 'preroute'))

    def net_of(ref, num):
        return next(p.GetNet() for p in fps[ref].Pads() if p.GetNumber() == num)

    T, B = pcbnew.F_Cu, pcbnew.B_Cu
    # TMC5240 motor outputs straight to J3 (J3 order matches: 1 OUT1B, 2 OUT2B, 3 OUT2A, 4 OUT1A)
    for pin, jpin, stub in (('18', '1', 0.69), ('19', '2', 1.59), ('22', '3', 1.59), ('23', '4', 0.69)):
        (px, py), (jx, jy) = pad_xy(fps['U2'], pin), pad_xy(fps['J3'], jpin)
        y1 = py + stub
        y2 = y1 + abs(px - jx)
        add_track(net_of('U2', pin), T, [(px, py), (px, y1), (jx, y2)], 0.3, 'T')
        add_track(net_of('U2', pin), T, [(jx, y2), (jx, jy)], 0.5, 'T')
    # TMC5240 VS pins into the In2 VMOT plane
    vmot = net_of('U2', '17')
    (x20, y20), (x21, _) = pad_xy(fps['U2'], '20'), pad_xy(fps['U2'], '21')
    v = ((x20 + x21) / 2, y20 + 0.94)
    add_track(vmot, T, [(x20, y20), v], 0.3, 'T')
    add_track(vmot, T, [(x21, y20), v], 0.3, 'T')
    add_via(*v, vmot)
    (x17, y17), (x24, _) = pad_xy(fps['U2'], '17'), pad_xy(fps['U2'], '24')
    for (x, y), vx in (((x17, y17), x17 - 0.75), ((x24, y17), x24 + 0.75)):
        add_track(vmot, T, [(x, y), (vx, y + 0.69)], 0.3, 'T')
        add_via(vx, y + 0.69, vmot)
    def via_clear(x, y, net, r=0.3 + 0.18):
        for f in fps.values():
            for p in f.Pads():
                if p.GetNetCode() == net.GetNetCode():
                    continue
                bb = p.GetBoundingBox()
                rr = (pcbnew.ToMM(bb.GetX()) - CX, pcbnew.ToMM(bb.GetY()) - CY,
                      pcbnew.ToMM(bb.GetRight()) - CX, pcbnew.ToMM(bb.GetBottom()) - CY)
                if rect_hits_circle(rr, x, y, r):
                    return False
        for t in board.GetTracks():
            if t.GetNetCode() == net.GetNetCode():
                continue
            tx, ty = pcbnew.ToMM(t.GetPosition().x) - CX, pcbnew.ToMM(t.GetPosition().y) - CY
            if t.Type() == pcbnew.PCB_VIA_T and math.hypot(tx - x, ty - y) < 0.6 + 0.18:
                return False
        return True

    # eFuse bars: U7 IN to a via (whole U7 sits in the VBUS_IN half of In2), U6 IN up into the VBUS_IN half
    # (via must be above the split), U6 OUT down into the VMOT half
    def bar_candidates(ref, num, d):
        pad = next(p for p in fps[ref].Pads() if p.GetNumber() == num)
        px, py = pad_xy(fps[ref], num)
        half = pcbnew.ToMM(pad.GetBoundingBox().GetHeight()) / 2
        return pad, px, [py + d * (half + e) for e in (0.7, 0.85, 1.0, 1.2, 1.5, 1.8)]

    jobs = []
    pad, px, c = bar_candidates('U7', '5', -1); jobs.append((pad, px, c + bar_candidates('U7', '5', 1)[2]))
    pad, px, _ = bar_candidates('U6', '5', -1); jobs.append((pad, px, [2.2, 2.0, 1.8, 1.6]))
    pad, px, c = bar_candidates('U6', '6', 1); jobs.append((pad, px, c))
    for pad, px, cands in jobs:
        spot = next((vy for vy in cands if via_clear(px, vy, pad.GetNet())), None)
        if spot is None:
            raise RuntimeError(f'no clear via spot for {pad.GetParentFootprint().GetReference()}.{pad.GetNumber()}')
        py = pcbnew.ToMM(pad.GetPosition().y) - CY
        add_track(pad.GetNet(), B, [(px, py), (px, spot)], 0.25, 'B')
        add_via(px, spot, pad.GetNet())
    # CH224Q VBUS pin (middle of a 0.4 mm row): straight out of the row to a via
    pad = next(p for p in fps['U4'].Pads() if p.GetNumber() == '8')
    px, py = pad_xy(fps['U4'], '8')
    out = -1 if py < pcbnew.ToMM(fps['U4'].GetPosition().y) - CY else 1
    vy = py + out * (pcbnew.ToMM(pad.GetBoundingBox().GetHeight()) / 2 + 0.66)
    add_track(pad.GetNet(), B, [(px, py), (px, vy)], 0.2, 'B')
    add_via(px, vy, pad.GetNet())
    print('pre-routes added')
    # a via pierces every layer: it must not touch another net's pad on either side
    via_errors = 0
    for v in [t for t in board.GetTracks() if t.Type() == pcbnew.PCB_VIA_T]:
        vx, vy = pcbnew.ToMM(v.GetPosition().x) - CX, pcbnew.ToMM(v.GetPosition().y) - CY
        for f in fps.values():
            for pad in f.Pads():
                if pad.GetNetCode() == v.GetNetCode():
                    continue
                b = pad.GetBoundingBox()
                r = (pcbnew.ToMM(b.GetX()) - CX, pcbnew.ToMM(b.GetY()) - CY,
                     pcbnew.ToMM(b.GetRight()) - CX, pcbnew.ToMM(b.GetBottom()) - CY)
                if rect_hits_circle(r, vx, vy, 0.3 + 0.15):
                    print(f'ERROR via ({vx:.2f},{vy:.2f}) {v.GetNetname()} hits {f.GetReference()}.{pad.GetNumber()} {pad.GetNetname()}')
                    via_errors += 1
    if via_errors:
        sys.exit(f'{via_errors} via/pad conflicts: fix pre-route or via-in-pad positions')

    tgts = {ref: target(ref) for ref in todo}
    # place parts closest to their targets' ICs first: sort by distance from board centre so the crowd fills outward
    failed = []
    for ref in sorted(todo, key=lambda r: (r not in TARGETS, math.hypot(*tgts[r]))):
        side = 'T' if ref in TOP_PASSIVES else 'B'
        res = placer.find(fps[ref], side, *tgts[ref])
        if res is None:
            failed.append(ref)
            continue
        placer.occupy(fps[ref], side, ref)
    if failed:
        print('COULD NOT PLACE:', failed)
        sys.exit(1)

    # silkscreen labels
    def silk(text, x, y, size=0.8, layer=pcbnew.F_SilkS, rot=0):
        t = pcbnew.PCB_TEXT(board)
        t.SetText(text)
        t.SetPosition(pcbnew.VECTOR2I(mm(CX + x), mm(CY + y)))
        t.SetLayer(layer)
        t.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size)))
        t.SetTextThickness(mm(size * 0.15))
        t.SetTextAngleDegrees(rot)
        if layer == pcbnew.B_SilkS:
            t.SetMirrored(True)
        board.Add(t)

    silk('IN', -10.6, 4.8, 0.9)
    silk('OUT', 10.4, 4.8, 0.9)
    silk('BT-Step v0.1', 0, 12.0, 0.9, pcbnew.B_SilkS)

    pcbnew.SaveBoard(OUT, board)
    n_top = sum(1 for f in fps.values() if f.GetLayer() == pcbnew.F_Cu)
    print(f'wrote {OUT}: {len(fps)} parts ({n_top} top, {len(fps) - n_top} bottom), {len(netitems)} nets')


if __name__ == '__main__':
    main()
