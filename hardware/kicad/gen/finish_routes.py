#!/usr/bin/env python3
"""Hand-finish the few connections Freerouting can't enter (fine-pitch / bar pads).

Run with KiCad's Python after routing:  finish_routes.py
Each fix tries candidate geometries and keeps the first that clears all other-net copper
(pads, tracks, vias) by CLR on every layer it touches. DRC afterwards is the real check.
"""
import math
import os
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
KDIR = os.path.dirname(HERE)
PCB = os.environ.get('BTSTEP_PCB', os.path.join(KDIR, 'bt-step.kicad_pcb'))
CX, CY = 100.0, 100.0
CLR = 0.16
VIA_D, VIA_DRILL = 0.6, 0.3
mm = pcbnew.FromMM
U = pcbnew.ToMM
SPLIT_Y = 2.9   # In2: VBUS_IN above, VMOT below


def rel(v):
    return U(v.x) - CX, U(v.y) - CY


def seg_dist(px, py, x0, y0, x1, y1):
    dx, dy = x1 - x0, y1 - y0
    L = dx * dx + dy * dy
    u = 0 if L == 0 else max(0, min(1, ((px - x0) * dx + (py - y0) * dy) / L))
    return math.hypot(px - x0 - u * dx, py - y0 - u * dy)


def seg_seg_dist(a, b):
    (ax0, ay0, ax1, ay1), (bx0, by0, bx1, by1) = a, b
    return min(seg_dist(ax0, ay0, *b), seg_dist(ax1, ay1, *b), seg_dist(bx0, by0, *a), seg_dist(bx1, by1, *a),
               *([0.0] if _intersect(a, b) else []))


def _intersect(a, b):
    def orient(p, q, r):
        return (q[0] - p[0]) * (r[1] - p[1]) - (q[1] - p[1]) * (r[0] - p[0])
    p1, p2, p3, p4 = (a[0], a[1]), (a[2], a[3]), (b[0], b[1]), (b[2], b[3])
    d1, d2, d3, d4 = orient(p3, p4, p1), orient(p3, p4, p2), orient(p1, p2, p3), orient(p1, p2, p4)
    return (d1 * d2 < 0) and (d3 * d4 < 0)


def rect_seg_dist(r, s):
    x0, y0, x1, y1 = r
    if x0 <= s[0] <= x1 and y0 <= s[1] <= y1 or x0 <= s[2] <= x1 and y0 <= s[3] <= y1:
        return 0.0
    edges = [(x0, y0, x1, y0), (x1, y0, x1, y1), (x1, y1, x0, y1), (x0, y1, x0, y0)]
    return min(seg_seg_dist(e, s) for e in edges)


class Copper:
    def __init__(self, board):
        self.items = []   # (layerset or None=all, kind, geom, netcode)
        for fp in board.GetFootprints():
            for p in fp.Pads():
                b = p.GetBoundingBox()
                r = (U(b.GetX()) - CX, U(b.GetY()) - CY, U(b.GetRight()) - CX, U(b.GetBottom()) - CY)
                layers = None if p.GetAttribute() in (pcbnew.PAD_ATTRIB_PTH, pcbnew.PAD_ATTRIB_NPTH) else \
                    {l for l in (pcbnew.F_Cu, pcbnew.B_Cu) if p.IsOnLayer(l)}
                self.items.append((layers, 'rect', r, p.GetNetCode()))
        for t in board.GetTracks():
            if t.Type() == pcbnew.PCB_VIA_T:
                x, y = rel(t.GetPosition())
                self.items.append((None, 'circle', (x, y, U(t.GetWidth(pcbnew.F_Cu)) / 2), t.GetNetCode()))
            else:
                (x0, y0), (x1, y1) = rel(t.GetStart()), rel(t.GetEnd())
                self.items.append(({t.GetLayer()}, 'seg', (x0, y0, x1, y1, U(t.GetWidth()) / 2), t.GetNetCode()))

    def seg_ok(self, seg, half_w, layer, net):
        for layers, kind, g, n in self.items:
            if n == net or (layers is not None and layer not in layers):
                continue
            if kind == 'rect':
                d = rect_seg_dist(g, seg)
            elif kind == 'circle':
                d = seg_dist(g[0], g[1], *seg) - g[2]
            else:
                d = seg_seg_dist(seg, g[:4]) - g[4]
            if d < half_w + CLR:
                return False
        return True

    def via_ok(self, x, y, net):
        r = VIA_D / 2
        for layers, kind, g, n in self.items:
            if n == net:
                continue
            if kind == 'rect':
                d = rect_seg_dist(g, (x, y, x, y))
            elif kind == 'circle':
                d = math.hypot(x - g[0], y - g[1]) - g[2]
            else:
                d = seg_dist(x, y, *g[:4]) - g[4]
            if d < r + CLR:
                return False
        return True


def add_track(board, net, layer, pts, w):
    for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
        t = pcbnew.PCB_TRACK(board)
        t.SetStart(pcbnew.VECTOR2I(mm(CX + x0), mm(CY + y0)))
        t.SetEnd(pcbnew.VECTOR2I(mm(CX + x1), mm(CY + y1)))
        t.SetLayer(layer)
        t.SetWidth(mm(w))
        t.SetNet(net)
        board.Add(t)


def add_via(board, net, x, y):
    v = pcbnew.PCB_VIA(board)
    v.SetPosition(pcbnew.VECTOR2I(mm(CX + x), mm(CY + y)))
    v.SetViaType(pcbnew.VIATYPE_THROUGH)
    v.SetWidth(mm(VIA_D))
    v.SetDrill(mm(VIA_DRILL))
    v.SetNet(net)
    board.Add(v)


def pad_of(board, ref, num):
    fp = board.FindFootprintByReference(ref)
    return next(p for p in fp.Pads() if p.GetNumber() == num)


def escape_to_via(board, cu, ref, num, w=0.2, want_region=None):
    """Run straight out of the pad's free end(s) and drop a via; want_region(x, y) filters via spots."""
    p = pad_of(board, ref, num)
    net = p.GetNet()
    layer = pcbnew.B_Cu if p.IsOnLayer(pcbnew.B_Cu) and not p.IsOnLayer(pcbnew.F_Cu) else pcbnew.F_Cu
    px, py = rel(p.GetPosition())
    b = p.GetBoundingBox()
    hw, hh = U(b.GetWidth()) / 2, U(b.GetHeight()) / 2
    dirs = [(0, -1), (0, 1)] if hh >= hw else [(-1, 0), (1, 0)]
    dirs += [(-1, 0), (1, 0)] if hh >= hw else [(0, -1), (0, 1)]
    for dx, dy in dirs:
        edge = hh if dy else hw
        for extra in (0.55, 0.65, 0.8, 1.0, 1.2, 1.5, 1.8):
            for side in (0.0, 0.25, -0.25, 0.5, -0.5):
                sx, sy = px + dx * edge, py + dy * edge                    # pad edge
                vx, vy = sx + dx * extra + (side if dy else 0), sy + dy * extra + (side if dx else 0)
                if want_region and not want_region(vx, vy):
                    continue
                pts = [(px, py), (sx + dx * extra * 0.5, sy + dy * extra * 0.5), (vx, vy)] if side else [(px, py), (vx, vy)]
                if all(cu.seg_ok((a[0], a[1], c[0], c[1]), w / 2, layer, net.GetNetCode()) for a, c in zip(pts, pts[1:])) \
                        and cu.via_ok(vx, vy, net.GetNetCode()):
                    add_track(board, net, layer, pts, w)
                    add_via(board, net, vx, vy)
                    print(f'{ref}.{num} [{net.GetNetname()}]: via at ({vx:.2f},{vy:.2f})')
                    return True
    print(f'{ref}.{num}: no legal escape found')
    return False


def connect_to_dangling(board, cu, ref, num, w=0.3):
    """Join a pad to the nearest free end of a same-net track on its layer, trying 1- and 2-segment paths."""
    p = pad_of(board, ref, num)
    net = p.GetNet()
    layer = pcbnew.F_Cu if p.IsOnLayer(pcbnew.F_Cu) else pcbnew.B_Cu
    px, py = rel(p.GetPosition())
    ends = []
    for t in board.GetTracks():
        if t.Type() != pcbnew.PCB_VIA_T and t.GetNetCode() == net.GetNetCode() and t.GetLayer() == layer:
            for e in (t.GetStart(), t.GetEnd()):
                ends.append(rel(e))
    ends.sort(key=lambda e: math.hypot(e[0] - px, e[1] - py))
    for ex, ey in ends[:4]:
        bends = [None, (px, ey), (ex, py), (px, py + (ey - py) * 0.5), ((px + ex) / 2, py + 0.6 * (1 if ey > py else -1))]
        for bend in bends:
            pts = [(px, py), (ex, ey)] if bend is None else [(px, py), bend, (ex, ey)]
            if all(cu.seg_ok((a[0], a[1], c[0], c[1]), w / 2, layer, net.GetNetCode()) for a, c in zip(pts, pts[1:])):
                add_track(board, net, layer, pts, w)
                print(f'{ref}.{num} [{net.GetNetname()}]: joined track end ({ex:.2f},{ey:.2f}) via {len(pts) - 1} segment(s)')
                return True
    print(f'{ref}.{num}: could not join a track end')
    return False


def main():
    board = pcbnew.LoadBoard(PCB)
    cu = Copper(board)
    vbus_region = lambda x, y: y < SPLIT_Y - 0.6     # via must land in the VBUS_IN half of In2
    ok = [
        escape_to_via(board, cu, 'U7', '5', w=0.25, want_region=vbus_region),
        escape_to_via(board, cu, 'U6', '5', w=0.25, want_region=vbus_region),
        escape_to_via(board, cu, 'U4', '8', w=0.2, want_region=vbus_region),
        connect_to_dangling(board, cu, 'U2', '22', w=0.25),
    ]
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(PCB, board)
    print('saved;', sum(ok), 'of', len(ok), 'fixes applied')


if __name__ == '__main__':
    main()
