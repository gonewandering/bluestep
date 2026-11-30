#!/usr/bin/env python3
"""Small A* maze router for the last few connections the autorouter leaves.

  maze_route.py REF.PAD:REF.PAD [REF.PAD:REF.PAD ...]

Grid 0.1 mm on all four copper layers. Other-net pads, tracks, vias and holes are inflated by
track half-width + clearance (vias: via radius + clearance); the board edge keeps 0.4 mm.
Inner layers cost more (a trace there cuts a plane, which the zone refill flows around).
Each routed connection becomes an obstacle for the next. DRC afterwards is the real check.
"""
import heapq
import math
import os
import sys

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
KDIR = os.path.dirname(HERE)
PCB = os.environ.get('BTSTEP_PCB', os.path.join(KDIR, 'bt-step-battery.kicad_pcb'))
CX, CY = 100.0, 100.0
HALF, CHAMFER = 20.0, 3.33
G = 0.05
N = int(round(2 * (HALF + 0.5) / G)) + 1
TRACK_W, CLR = float(os.environ.get('MAZE_W', '0.2')), 0.15
VIA_D, VIA_DRILL = float(os.environ.get('MAZE_VIA', '0.6')), 0.3
LAYERS = [pcbnew.F_Cu, pcbnew.In1_Cu, pcbnew.In2_Cu, pcbnew.B_Cu]
LAYER_COST = [1.0, 2.5, 2.5, 1.0]
# battery variant: the inner layers are planes that must stay whole, so tracks keep to the outer layers
# unless MAZE_INNER=1 is set
INNER_OK = os.environ.get('MAZE_INNER', '0') == '1'
VIA_COST = 12.0
mm = pcbnew.FromMM
U = pcbnew.ToMM

ax = (np.arange(N) * G) - (HALF + 0.5)
XX, YY = np.meshgrid(ax, ax, indexing='ij')     # XX[i, j] = x of column i


def idx(v):
    return int(round((v + HALF + 0.5) / G))


def window(x0, y0, x1, y1, pad):
    i0, i1 = max(0, idx(x0 - pad) - 1), min(N, idx(x1 + pad) + 2)
    j0, j1 = max(0, idx(y0 - pad) - 1), min(N, idx(y1 + pad) + 2)
    return i0, i1, j0, j1


class Item:
    """One copper object: per-layer membership and two inflated masks (trace, via)."""
    def __init__(self, net, layers, dist_fn, bbox):
        self.net, self.layers = net, layers
        rt = TRACK_W / 2 + CLR + G / 2
        rv = VIA_D / 2 + CLR + G / 2
        self.win = window(*bbox, rv)
        i0, i1, j0, j1 = self.win
        d = dist_fn(XX[i0:i1, j0:j1], YY[i0:i1, j0:j1])
        self.mt, self.mv = d < rt, d < rv


def rect_dist(r):
    x0, y0, x1, y1 = r
    return lambda X, Y: np.hypot(np.maximum(np.maximum(x0 - X, X - x1), 0), np.maximum(np.maximum(y0 - Y, Y - y1), 0))


def seg_dist(x0, y0, x1, y1, hw):
    dx, dy = x1 - x0, y1 - y0
    L = dx * dx + dy * dy

    def f(X, Y):
        u = np.zeros_like(X) if L == 0 else np.clip(((X - x0) * dx + (Y - y0) * dy) / L, 0, 1)
        return np.hypot(X - x0 - u * dx, Y - y0 - u * dy) - hw
    return f


def collect(board):
    items = []
    allL = set(range(4))
    for fp in board.GetFootprints():
        for p in fp.Pads():
            b = p.GetBoundingBox()
            r = (U(b.GetX()) - CX, U(b.GetY()) - CY, U(b.GetRight()) - CX, U(b.GetBottom()) - CY)
            if p.GetAttribute() in (pcbnew.PAD_ATTRIB_PTH, pcbnew.PAD_ATTRIB_NPTH):
                layers = allL
            else:
                layers = {i for i, l in enumerate(LAYERS) if p.IsOnLayer(l)}
            net = p.GetNetCode() if p.GetAttribute() != pcbnew.PAD_ATTRIB_NPTH else -1
            items.append(Item(net, layers, rect_dist(r), r))
    for t in board.GetTracks():
        if t.Type() == pcbnew.PCB_VIA_T:
            x, y = U(t.GetPosition().x) - CX, U(t.GetPosition().y) - CY
            rad = U(t.GetWidth(pcbnew.F_Cu)) / 2
            items.append(Item(t.GetNetCode(), allL, seg_dist(x, y, x, y, rad), (x - rad, y - rad, x + rad, y + rad)))
        else:
            if t.GetLayer() not in LAYERS:
                continue
            (x0, y0), (x1, y1) = [(U(v.x) - CX, U(v.y) - CY) for v in (t.GetStart(), t.GetEnd())]
            hw = U(t.GetWidth()) / 2
            items.append(Item(t.GetNetCode(), {LAYERS.index(t.GetLayer())}, seg_dist(x0, y0, x1, y1, hw),
                              (min(x0, x1) - hw, min(y0, y1) - hw, max(x0, x1) + hw, max(y0, y1) + hw)))
    return items


def outside_mask(inset):
    h = HALF - inset
    c = CHAMFER - inset * (2 - math.sqrt(2))
    return (np.abs(XX) > h) | (np.abs(YY) > h) | (np.abs(XX) + np.abs(YY) > 2 * h - c)


def blocked_maps(items, net):
    tb = np.zeros((4, N, N), bool)
    vb = outside_mask(0.3 + VIA_D / 2)
    edge = outside_mask(0.3 + TRACK_W / 2)
    for L in range(4):
        tb[L] |= edge
    if not INNER_OK:
        tb[1] = True
        tb[2] = True
    for it in items:
        if it.net == net and net > 0:
            continue
        i0, i1, j0, j1 = it.win
        for L in it.layers:
            tb[L, i0:i1, j0:j1] |= it.mt
        vb[i0:i1, j0:j1] |= it.mv
    return tb, vb


def pad_cells(board, ref, num):
    fp = board.FindFootprintByReference(ref)
    p = next(pp for pp in fp.Pads() if pp.GetNumber() == num)
    b = p.GetBoundingBox()
    x0, y0, x1, y1 = U(b.GetX()) - CX, U(b.GetY()) - CY, U(b.GetRight()) - CX, U(b.GetBottom()) - CY
    cells = set()
    layers = [i for i, l in enumerate(LAYERS) if p.IsOnLayer(l)] if p.GetAttribute() == pcbnew.PAD_ATTRIB_SMD else list(range(4))
    shrink = min(TRACK_W / 2, (x1 - x0) / 2 - 0.01, (y1 - y0) / 2 - 0.01)
    for i in range(idx(x0 + shrink), idx(x1 - shrink) + 1):
        for j in range(idx(y0 + shrink), idx(y1 - shrink) + 1):
            for L in layers:
                cells.add((L, i, j))
    if ref == 'U9' and num in ('1', '9', '16', '24'):
        cells = set()   # battery variant: L-shaped corner pads; their bounding box is mostly bare board, the anchor is copper
    if not cells:   # tiny pad: use its centre
        cx, cy = U(p.GetPosition().x) - CX, U(p.GetPosition().y) - CY
        cells = {(L, idx(cx), idx(cy)) for L in layers}
    return p, cells


def astar(tb, vb, src, dst):
    tx = np.mean([c[1] for c in dst]); ty = np.mean([c[2] for c in dst])
    h = lambda i, j: math.hypot(i - tx, j - ty) * 0.9
    openq, came, gbest = [], {}, {}
    for s in src:
        gbest[s] = 0.0
        heapq.heappush(openq, (h(s[1], s[2]), 0.0, s))
    moves = [(1, 0, 1.0), (-1, 0, 1.0), (0, 1, 1.0), (0, -1, 1.0),
             (1, 1, 1.4142), (1, -1, 1.4142), (-1, 1, 1.4142), (-1, -1, 1.4142)]
    while openq:
        f, gc, cur = heapq.heappop(openq)
        if cur in dst:
            path = [cur]
            while path[-1] in came:
                path.append(came[path[-1]])
            return path[::-1]
        if gc > gbest.get(cur, 1e18):
            continue
        L, i, j = cur
        nbrs = []
        for di, dj, c in moves:
            ni, nj = i + di, j + dj
            if not (0 <= ni < N and 0 <= nj < N) or tb[L, ni, nj]:
                continue
            if di and dj and (tb[L, i + di, j] or tb[L, i, j + dj]):
                continue
            nbrs.append(((L, ni, nj), c * LAYER_COST[L]))
        if not vb[i, j]:
            for L2 in range(4):
                if L2 != L and not tb[L2, i, j]:
                    nbrs.append(((L2, i, j), VIA_COST))
        for nxt, c in nbrs:
            ng = gc + c
            if ng < gbest.get(nxt, 1e18):
                gbest[nxt] = ng
                came[nxt] = cur
                heapq.heappush(openq, (ng + h(nxt[1], nxt[2]), ng, nxt))
    return None


def emit(board, net, path):
    """Turn a cell path into tracks (collinear runs merged) and vias at layer changes."""
    xy = lambda c: ((c[1] * G) - (HALF + 0.5), (c[2] * G) - (HALF + 0.5))
    new = []
    run = [path[0]]
    for c in path[1:]:
        if c[0] != run[-1][0]:                       # layer change -> via
            x, y = xy(c)
            v = pcbnew.PCB_VIA(board)
            v.SetPosition(pcbnew.VECTOR2I(mm(CX + x), mm(CY + y)))
            v.SetViaType(pcbnew.VIATYPE_THROUGH)
            v.SetWidth(mm(VIA_D)); v.SetDrill(mm(VIA_DRILL)); v.SetNet(net)
            board.Add(v); new.append(v)
            new += _segments(board, net, run, xy)
            run = [c]
        else:
            run.append(c)
    new += _segments(board, net, run, xy)
    return new


def _segments(board, net, run, xy):
    if len(run) < 2:
        return []
    pts = [run[0]]
    for a, b, c in zip(run, run[1:], run[2:]):
        if (b[1] - a[1], b[2] - a[2]) != (c[1] - b[1], c[2] - b[2]):
            pts.append(b)
    pts.append(run[-1])
    out = []
    for a, b in zip(pts, pts[1:]):
        (x0, y0), (x1, y1) = xy(a), xy(b)
        t = pcbnew.PCB_TRACK(board)
        t.SetStart(pcbnew.VECTOR2I(mm(CX + x0), mm(CY + y0)))
        t.SetEnd(pcbnew.VECTOR2I(mm(CX + x1), mm(CY + y1)))
        t.SetLayer(LAYERS[a[0]]); t.SetWidth(mm(TRACK_W)); t.SetNet(net)
        board.Add(t); out.append(t)
    return out


def main(pairs):
    board = pcbnew.LoadBoard(PCB)
    items = collect(board)
    done = 0
    for pair in pairs:
        (ra, pa), (rb, pb) = [s.split('.', 1) for s in pair.split(':')]
        padA, src = pad_cells(board, ra, pa)
        padB, dst = pad_cells(board, rb, pb)
        net = padA.GetNetCode()
        tb, vb = blocked_maps(items, net)
        src = {c for c in src if not tb[c]} or src
        dst = {c for c in dst if not tb[c]} or dst
        path = astar(tb, vb, src, dst)
        if path is None:
            print(f'{pair} [{padA.GetNetname()}]: NO PATH')
            continue
        new = emit(board, padA.GetNet(), path)
        nv = sum(1 for t in new if t.Type() == pcbnew.PCB_VIA_T)
        length = sum(math.hypot(t.GetEnd().x - t.GetStart().x, t.GetEnd().y - t.GetStart().y) for t in new
                     if t.Type() != pcbnew.PCB_VIA_T) / 1e6
        layers = sorted({board.GetLayerName(t.GetLayer()) for t in new if t.Type() != pcbnew.PCB_VIA_T})
        print(f'{pair} [{padA.GetNetname()}]: routed {length:.1f} mm on {layers}, {nv} via(s)')
        for t in new:   # later connections must avoid this one
            if t.Type() == pcbnew.PCB_VIA_T:
                x, y = U(t.GetPosition().x) - CX, U(t.GetPosition().y) - CY
                items.append(Item(net, set(range(4)), seg_dist(x, y, x, y, VIA_D / 2), (x - 0.3, y - 0.3, x + 0.3, y + 0.3)))
            else:
                (x0, y0), (x1, y1) = [(U(v.x) - CX, U(v.y) - CY) for v in (t.GetStart(), t.GetEnd())]
                items.append(Item(net, {LAYERS.index(t.GetLayer())}, seg_dist(x0, y0, x1, y1, TRACK_W / 2),
                                  (min(x0, x1) - 0.1, min(y0, y1) - 0.1, max(x0, x1) + 0.1, max(y0, y1) + 0.1)))
        done += 1
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(PCB, board)
    print(f'saved; routed {done} of {len(pairs)}')
    sys.stdout.flush()
    os._exit(0)     # battery variant: skip interpreter teardown (KiCad 10.0.8 can segfault there)


if __name__ == '__main__':
    main(sys.argv[1:])
