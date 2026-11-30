#!/usr/bin/env python3
"""Build bt-step.kicad_pcb from gen/netlist.json and gen/placement.py (explicit, hand-planned placement).

Run with KiCad's bundled Python:
  $KPY hardware/kicad/gen/gen_board.py                build the board
  $KPY hardware/kicad/gen/gen_board.py --pads U2 U6   also print pad positions of those parts

Coordinates are mm relative to the board centre (= motor shaft axis): +x right, +y down, seen from the top.
USB IN is on the left edge, USB OUT on the right, motor and AUX connectors on the bottom edge.
"""
import importlib
import json
import math
import os
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
KDIR = os.path.dirname(HERE)
sys.path.insert(0, HERE)
OUT = os.environ.get('BTSTEP_PCB', os.path.join(KDIR, 'bt-step-battery.kicad_pcb'))
KSHARE = '/Applications/KiCad/KiCad.app/Contents/SharedSupport/footprints'
FP_LIBS = {
    'btstep': os.path.join(KDIR, 'lib', 'btstep.pretty'),
    'Resistor_SMD': os.path.join(KSHARE, 'Resistor_SMD.pretty'),
    'Capacitor_SMD': os.path.join(KSHARE, 'Capacitor_SMD.pretty'),
    'MountingHole': os.path.join(KSHARE, 'MountingHole.pretty'),
}
CX, CY = 100.0, 100.0
HALF, CHAMFER = 20.0, 3.33
HOLE = 15.5
KEEP_TOP, KEEP_BOT = 3.6, 3.35      # case boss / printed spacer radius around each M3 hole
mm = pcbnew.FromMM
U = pcbnew.ToMM


def octagon(h, c):
    return [(h - c, -h), (h, -h + c), (h, h - c), (h - c, h), (-h + c, h), (-h, h - c), (-h, -h + c), (-h + c, -h)]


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
    want = pcbnew.B_Cu if side == 'B' else pcbnew.F_Cu
    if fp.GetLayer() != want:
        fp.SetLayerAndFlip(want)


def pad_xy(fp, num):
    for p in fp.Pads():
        if p.GetNumber() == num:
            v = p.GetPosition()
            return round(U(v.x) - CX, 3), round(U(v.y) - CY, 3)
    raise KeyError(f'{fp.GetReference()} pad {num}')


def body_rect(fp):
    """Courtyard merged with pads, in board-relative mm."""
    side = pcbnew.B_CrtYd if fp.GetLayer() == pcbnew.B_Cu else pcbnew.F_CrtYd
    cy = fp.GetCourtyard(side)
    b = cy.BBox() if cy.OutlineCount() else None
    for p in fp.Pads():
        if b is None:
            b = p.GetBoundingBox()
        else:
            b.Merge(p.GetBoundingBox())
    return (U(b.GetX()) - CX, U(b.GetY()) - CY, U(b.GetRight()) - CX, U(b.GetBottom()) - CY)


def build():
    P = importlib.import_module('placement')
    nl = json.load(open(os.path.join(HERE, 'netlist.json')))
    padnet = {(ref, pin): net for net, nodes in nl['nets'].items() for ref, pin in nodes}

    board = pcbnew.BOARD()
    board.SetCopperLayerCount(4)
    bds = board.GetDesignSettings()
    bds.m_TrackMinWidth = mm(0.1)
    bds.m_MinClearance = mm(0.09)
    bds.m_ViasMinSize = mm(0.45)
    bds.m_MinThroughDrill = mm(0.25)
    bds.m_CopperEdgeClearance = mm(0.3)

    nets = {}
    for name in sorted(nl['nets']):
        ni = pcbnew.NETINFO_ITEM(board, name)
        board.Add(ni)
        nets[name] = ni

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

    for i, (sx, sy) in enumerate(((-1, -1), (1, -1), (1, 1), (-1, 1)), start=1):
        h = load_fp('MountingHole:MountingHole_3.2mm_M3')
        h.SetReference(f'H{i}')
        h.SetValue('M3')
        h.Reference().SetLayer(pcbnew.F_Fab)
        h.Value().SetVisible(False)
        board.Add(h)
        place(h, 'T', sx * HOLE, sy * HOLE, 0)

    fps = {}
    missing = [p['ref'] for p in nl['parts'] if p['ref'] not in P.PLACE]
    if missing:
        sys.exit(f'placement.py has no entry for: {missing}')
    for p in nl['parts']:
        fp = load_fp(p['footprint'])
        fp.SetReference(p['ref'])
        fp.SetValue(p['value'])
        board.Add(fp)
        for pad in fp.Pads():
            net = padnet.get((p['ref'], pad.GetNumber()))
            if net:
                pad.SetNet(nets[net])
            if p['footprint'].startswith('btstep:USB-C'):
                pad.SetLocalClearance(mm(0.09))   # HRO footprint: GND/VBUS pads are 0.1 mm apart by design
                if pad.GetAttribute() == pcbnew.PAD_ATTRIB_PTH and not pad.GetNumber():
                    pad.SetAttribute(pcbnew.PAD_ATTRIB_NPTH)
        side, x, y, rot = P.PLACE[p['ref']]
        place(fp, side, x, y, rot)
        # reference designators and values on the fab layers: keeps the tiny board's silkscreen clean
        fab = pcbnew.B_Fab if side == 'B' else pcbnew.F_Fab
        fp.Reference().SetLayer(fab)
        fp.Value().SetLayer(fab)
        fp.Value().SetVisible(False)
        fps[p['ref']] = fp

    # ---- placement checks (report only)
    problems = []
    rects = {ref: (P.PLACE[ref][0], body_rect(fp)) for ref, fp in fps.items()}
    refs = sorted(rects)
    for i, a in enumerate(refs):
        sa, ra = rects[a]
        h = HALF - 0.25
        inside = all(abs(x) <= h and abs(y) <= h and abs(x) + abs(y) <= 2 * h - CHAMFER
                     for x, y in ((ra[0], ra[1]), (ra[2], ra[1]), (ra[0], ra[3]), (ra[2], ra[3])))
        if not inside and a not in ('J1', 'J2', 'J3', 'J4', 'J5'):
            problems.append(f'{a} outside board')
        keep = KEEP_BOT if sa == 'B' else KEEP_TOP
        for sx in (-1, 1):
            for sy in (-1, 1):
                nx = min(max(sx * HOLE, ra[0]), ra[2])
                ny = min(max(sy * HOLE, ra[1]), ra[3])
                if math.hypot(nx - sx * HOLE, ny - sy * HOLE) < keep:
                    problems.append(f'{a} inside hole keep-out')
        for b in refs[i + 1:]:
            sb, rb = rects[b]
            if sa == sb:
                ox = min(ra[2], rb[2]) - max(ra[0], rb[0])
                oy = min(ra[3], rb[3]) - max(ra[1], rb[1])
                if ox > 0.02 and oy > 0.02:
                    problems.append(f'{a} overlaps {b} by {min(ox, oy):.2f} mm')
    for msg in problems:
        print('PLACEMENT:', msg)

    if hasattr(P, 'copper'):
        P.copper(board, fps, nets, pad_xy)

    for text, x, y, size, layer in getattr(P, 'SILK', []):
        t = pcbnew.PCB_TEXT(board)
        t.SetText(text)
        t.SetPosition(pcbnew.VECTOR2I(mm(CX + x), mm(CY + y)))
        t.SetLayer(pcbnew.B_SilkS if layer == 'B' else pcbnew.F_SilkS)
        t.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size)))
        t.SetTextThickness(mm(size * 0.15))
        if layer == 'B':
            t.SetMirrored(True)
        board.Add(t)

    pcbnew.SaveBoard(OUT, board)
    n_top = sum(1 for r in fps if P.PLACE[r][0] == 'T')
    print(f'wrote {OUT}: {len(fps)} parts ({n_top} top, {len(fps) - n_top} bottom), {len(nets)} nets, '
          f'{len(problems)} placement warnings')
    return fps


if __name__ == '__main__':
    fps = build()
    if '--pads' in sys.argv:
        for ref in sys.argv[sys.argv.index('--pads') + 1:]:
            fp = fps[ref]
            print(ref, ' '.join(f"{p.GetNumber()}[{p.GetNetname() or '.'}]@{pad_xy(fp, p.GetNumber())}"
                                for p in fp.Pads() if p.GetNumber()))
