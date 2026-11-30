#!/usr/bin/env python3
"""Print a board's geometry as text, in mm from the board centre (planning aid; reads only).

  $KPY gen/dump_board.py BOARD.kicad_pcb [--tracks] [--pads REF ...]

FP   ref side x y rot  x0 y0 x1 y1 (courtyard + pads)  value
PAD  ref.num net x y w h
TRK  net layer x0 y0 x1 y1 width locked     (with --tracks)
VIA  net x y diameter locked                (with --tracks)
"""
import sys

import pcbnew

CX, CY = 100.0, 100.0
U = pcbnew.ToMM


def rel(v):
    return round(U(v.x) - CX, 3), round(U(v.y) - CY, 3)


def body_rect(fp):
    side = pcbnew.B_CrtYd if fp.GetLayer() == pcbnew.B_Cu else pcbnew.F_CrtYd
    cy = fp.GetCourtyard(side)
    b = cy.BBox() if cy.OutlineCount() else None
    for p in fp.Pads():
        if b is None:
            b = p.GetBoundingBox()
        else:
            b.Merge(p.GetBoundingBox())
    return tuple(round(v, 2) for v in (U(b.GetX()) - CX, U(b.GetY()) - CY, U(b.GetRight()) - CX, U(b.GetBottom()) - CY))


def main():
    path = sys.argv[1]
    want_tracks = '--tracks' in sys.argv
    pads_for = set(sys.argv[sys.argv.index('--pads') + 1:]) if '--pads' in sys.argv else None
    board = pcbnew.LoadBoard(path)
    for fp in sorted(board.GetFootprints(), key=lambda f: f.GetReference()):
        ref = fp.GetReference()
        side = 'B' if fp.GetLayer() == pcbnew.B_Cu else 'T'
        x, y = rel(fp.GetPosition())
        print('FP', ref, side, x, y, fp.GetOrientationDegrees(), *body_rect(fp), fp.GetValue())
        if pads_for is None or ref in pads_for or 'ALL' in pads_for:
            for p in fp.Pads():
                px, py = rel(p.GetPosition())
                bb = p.GetBoundingBox()
                print('  PAD', f'{ref}.{p.GetNumber() or "-"}', p.GetNetname() or '.', px, py,
                      round(U(bb.GetWidth()), 2), round(U(bb.GetHeight()), 2),
                      'TH' if p.GetAttribute() in (pcbnew.PAD_ATTRIB_PTH, pcbnew.PAD_ATTRIB_NPTH) else 'SMD')
    if want_tracks:
        names = {pcbnew.F_Cu: 'F', pcbnew.In1_Cu: 'In1', pcbnew.In2_Cu: 'In2', pcbnew.B_Cu: 'B'}
        for t in board.GetTracks():
            if t.Type() == pcbnew.PCB_VIA_T:
                print('VIA', t.GetNetname(), *rel(t.GetPosition()), U(t.GetWidth(pcbnew.F_Cu)), int(t.IsLocked()))
            else:
                print('TRK', t.GetNetname(), names.get(t.GetLayer(), t.GetLayer()), *rel(t.GetStart()), *rel(t.GetEnd()),
                      U(t.GetWidth()), int(t.IsLocked()))
        for z in board.Zones():
            bb = z.GetBoundingBox()
            print('ZONE', z.GetNetname(), names.get(z.GetLayer(), z.GetLayer()),
                  round(U(bb.GetX()) - CX, 2), round(U(bb.GetY()) - CY, 2),
                  round(U(bb.GetRight()) - CX, 2), round(U(bb.GetBottom()) - CY, 2))


if __name__ == '__main__':
    main()
