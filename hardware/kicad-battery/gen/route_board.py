#!/usr/bin/env python3
"""Routing helpers for bt-step.kicad_pcb (run with KiCad's bundled Python).

  route_board.py prep    add inner-layer planes, export bt-step.dsn for Freerouting
  route_board.py import  import bt-step.ses, add outer-layer pours, fill zones, save

Planes: In1.Cu = GND (whole board), In2.Cu = VBUS_IN (whole board).
Pours added after routing: VMOT on F.Cu around the driver, VBUS_OUT on B.Cu near J2/U7,
GND on both outer layers everywhere else (lowest priority).
"""
import os
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
KDIR = os.path.dirname(HERE)
PCB = os.environ.get('BTSTEP_PCB', os.path.join(KDIR, 'bt-step-battery.kicad_pcb'))
DSN = os.path.splitext(PCB)[0] + '.dsn'
SES = os.path.splitext(PCB)[0] + '.ses'
PLANES_MODE = os.environ.get('BTSTEP_PLANES', '1')   # 1: all inner planes while routing; gnd: only In1 GND; 0: none
PLANES = PLANES_MODE != '0'
CX, CY = 100.0, 100.0
HALF, CHAMFER = 20.0, 3.33
mm = pcbnew.FromMM


def octagon(h, c):
    return [(h - c, -h), (h, -h + c), (h, h - c), (h - c, h), (-h + c, h), (-h, h - c), (-h, -h + c), (-h + c, -h)]


def add_zone(board, net, layer, pts, priority=0, clearance=0.2, min_w=0.2, thermal=True):
    z = pcbnew.ZONE(board)
    z.SetLayer(layer)
    z.SetNet(board.FindNet(net))
    z.SetAssignedPriority(priority)
    z.SetLocalClearance(mm(clearance))
    z.SetMinThickness(mm(min_w))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL if thermal else pcbnew.ZONE_CONNECTION_FULL)
    z.SetThermalReliefGap(mm(0.25))
    z.SetThermalReliefSpokeWidth(mm(0.35))
    ol = z.Outline()
    ol.NewOutline()
    for x, y in pts:
        ol.Append(mm(CX + x), mm(CY + y))
    z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    board.Add(z)
    return z


def board_poly(inset=0.3):
    return octagon(HALF - inset, CHAMFER - inset * (2 - 2 ** 0.5))


SPLIT_Y = 3.2   # board-relative y of the In2 VBUS_IN / VMOT split
# In2 VBUS_OUT island under J2, reaching south far enough to take in the bleed resistor R41
OUT_ISLAND = [(9.05, 1.4), (9.05, 6.0), (12.0, 6.0), (12.0, 3.6), (13.0, 3.6), (13.0, -3.6), (9.9, -3.6), (9.9, 1.4)]
INNER_SIGNALS = os.environ.get('BTSTEP_INNER_SIGNALS', '0')   # 0: none, in2: In2 only, 1: both inner layers


def fix_dsn(path):
    """Mark the inner layers as plane-only so the autorouter keeps signals on the outer layers."""
    if INNER_SIGNALS == '1':
        return
    import re
    pat = r'(\(layer In1\.Cu\s+\(type )signal' if INNER_SIGNALS == 'in2' else r'(\(layer In[12]\.Cu\s+\(type )signal'
    txt = open(path).read()
    txt, n = re.subn(pat, r'\1power', txt)
    open(path, 'w').write(txt)
    print(f'  DSN: {n} inner layers set to plane-only')


def clip_y(poly, ymin, ymax):
    """Clip a polygon to ymin <= y <= ymax (Sutherland-Hodgman, None = unbounded)."""
    def clip(pts, keep, cross_y):
        out = []
        for i in range(len(pts)):
            a, b = pts[i - 1], pts[i]
            ka, kb = keep(a), keep(b)
            if ka and kb:
                out.append(b)
            elif ka != kb:
                t = (cross_y - a[1]) / (b[1] - a[1])
                out.append((a[0] + t * (b[0] - a[0]), cross_y))
                if kb:
                    out.append(b)
        return out
    if ymin is not None:
        poly = clip(poly, lambda p: p[1] >= ymin, ymin)
    if ymax is not None:
        poly = clip(poly, lambda p: p[1] <= ymax, ymax)
    return poly


def clip_x(poly, xmin, xmax):
    """Clip a polygon to xmin <= x <= xmax (None = unbounded)."""
    return [(x, y) for y, x in clip_y([(y, x) for x, y in poly], xmin, xmax)]


def clip_rect(x0, y0, x1, y1):
    """The part of the board inside a rectangle."""
    return clip_x(clip_y(board_poly(), y0, y1), x0, x1)


# Battery variant, In2 (board-relative mm):
WEST_X = -10.3                              # VBUS_IN runs down the west edge from the IN connector to the charger
VBUS_FINGER = (-10.4, 17.6, -5.5, 19.75)    # ...and along the south edge to the charger's VBUS / VAC pins
# ground island under the charger, its inductor and the BAT / SYS caps, reaching south under the PMID capacitor row
CHG_GND = [(-10.1, 10.5), (8.6, 10.5), (8.6, 19.7), (-5.3, 19.7), (-5.3, 17.45), (-10.1, 17.45)]


def add_inner_planes(board, gnd=True, in2=True):
    if gnd:
        add_zone(board, 'GND', pcbnew.In1_Cu, board_poly())
    if not in2:
        return
    # In2 split: VBUS_IN above the driver, VMOT below it (every TMC5240 VS pin drops a via into it)
    add_zone(board, 'VBUS_IN', pcbnew.In2_Cu, clip_y(board_poly(), None, SPLIT_Y - 0.15))
    add_zone(board, 'VMOT', pcbnew.In2_Cu, clip_y(board_poly(), SPLIT_Y + 0.15, None))
    add_zone(board, 'VBUS_OUT', pcbnew.In2_Cu, OUT_ISLAND, priority=2, thermal=False)
    # battery variant: VBUS_IN west strip and south finger, ground island under the charger (all cut out of VMOT)
    add_zone(board, 'VBUS_IN', pcbnew.In2_Cu, clip_rect(None, SPLIT_Y - 0.4, WEST_X, None), priority=1)
    add_zone(board, 'VBUS_IN', pcbnew.In2_Cu, clip_rect(VBUS_FINGER[0], VBUS_FINGER[1], VBUS_FINGER[2], VBUS_FINGER[3]),
             priority=3, thermal=False)
    add_zone(board, 'GND', pcbnew.In2_Cu, CHG_GND, priority=2, thermal=False)


def prep():
    board = pcbnew.LoadBoard(PCB)
    for z in list(board.Zones()):
        board.Remove(z)
    if PLANES:
        add_inner_planes(board, gnd=True, in2=PLANES_MODE != 'gnd')
    pcbnew.SaveBoard(PCB, board)
    ok = pcbnew.ExportSpecctraDSN(board, DSN)
    fix_dsn(DSN)
    print('DSN export', 'ok' if ok else 'FAILED', DSN)


def rect(x0, y0, x1, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


R2_DSN = os.path.splitext(PCB)[0] + '.r2.dsn'
R2_SES = os.path.splitext(PCB)[0] + '.r2.ses'


_KEEP = []     # battery variant: items taken off a board are kept referenced here; letting Python free them
               # crashed KiCad 10.0.8 (segfault in the next board call, or when the interpreter shut down)


def repass_prep():
    """Export the routed board (inner planes only) so Freerouting can continue from the existing wiring."""
    board = pcbnew.LoadBoard(PCB)
    for z in list(board.Zones()):
        keep = PLANES and (z.GetLayer() == pcbnew.In1_Cu or (z.GetLayer() == pcbnew.In2_Cu and PLANES_MODE != 'gnd'))
        if not keep:
            board.Remove(z)
            _KEEP.append(z)
    ok = pcbnew.ExportSpecctraDSN(board, R2_DSN)
    fix_dsn(R2_DSN)
    print('second-pass DSN export', 'ok' if ok else 'FAILED', R2_DSN)


def do_import(ses=None):
    board = pcbnew.LoadBoard(PCB)
    layers = {z.GetLayer() for z in board.Zones()}
    ok = pcbnew.ImportSpecctraSES(board, ses or SES)
    print('SES import', 'ok' if ok else 'FAILED', ses or SES)
    if not ok:
        sys.exit(1)
    if pcbnew.In1_Cu not in layers or pcbnew.In2_Cu not in layers:
        add_inner_planes(board, gnd=pcbnew.In1_Cu not in layers, in2=pcbnew.In2_Cu not in layers)
    if pcbnew.F_Cu not in layers:
        # outer-layer pours (higher priority wins where they overlap); VMOT has its In2 plane
        add_zone(board, 'GND', pcbnew.F_Cu, board_poly(), priority=0)
        add_zone(board, 'GND', pcbnew.B_Cu, board_poly(), priority=0)
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(PCB, board)
    tracks = [t for t in board.GetTracks()]
    vias = [t for t in tracks if t.Type() == pcbnew.PCB_VIA_T]
    print(f'saved {PCB}: {len(tracks) - len(vias)} track segments, {len(vias)} vias')


KCLI = '/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli'


def drc(path):
    import json
    import subprocess
    import tempfile
    out = tempfile.NamedTemporaryFile(suffix='.json', delete=False).name
    subprocess.run([KCLI, 'pcb', 'drc', '--format', 'json', '--severity-all', '-o', out, path],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    d = json.load(open(out))
    os.remove(out)
    return d


def cleanup_once():
    """One pass: delete vias/tracks DRC reports as dangling (router leftovers), refill, save."""
    d = drc(PCB)
    spots = [(i['pos']['x'], i['pos']['y']) for v in d['violations'] if v['type'] in ('via_dangling', 'track_dangling')
             for i in v['items'][:1]]
    if not spots:
        print('removed 0 dangling vias/tracks')
        return
    board = pcbnew.LoadBoard(PCB)
    zones = board.Zones()
    gone = 0
    for t in list(board.GetTracks()):
        if t.IsLocked():
            continue
        if t.Type() == pcbnew.PCB_VIA_T:
            pts = [t.GetPosition()]
        else:   # DRC reports a dangling track at its midpoint or an end
            s, e = t.GetStart(), t.GetEnd()
            pts = [s, e, pcbnew.VECTOR2I((s.x + e.x) // 2, (s.y + e.y) // 2)]
        if any(abs(pcbnew.ToMM(p.x) - sx) < 0.01 and abs(pcbnew.ToMM(p.y) - sy) < 0.01 for p in pts for sx, sy in spots):
            board.Remove(t)
            _KEEP.append(t)
            gone += 1
    pcbnew.ZONE_FILLER(board).Fill(zones)
    pcbnew.SaveBoard(PCB, board)
    print(f'removed {gone} dangling vias/tracks')


def cleanup():
    """Repeat cleanup_once in fresh processes (KiCad's SWIG state breaks on reload after removals), then DRC."""
    import subprocess
    for _ in range(4):
        out = subprocess.run([sys.executable, os.path.abspath(__file__), 'cleanup1'], capture_output=True, text=True,
                             env=os.environ).stdout
        line = next((l for l in out.splitlines() if l.startswith('removed')), 'removed ?')
        print(line)
        if line.startswith('removed 0'):
            break
    d = drc(PCB)
    from collections import Counter
    print('DRC:', len(d['violations']), 'violations', dict(Counter(v['type'] for v in d['violations'])),
          '| unconnected:', len(d['unconnected_items']))


def ripup(radius=None):
    """Delete unlocked tracks/vias near every unconnected item (from DRC) so the next pass can redo the area."""
    import math
    radius = float(radius or os.environ.get('BTSTEP_RIPUP_R', '2.0'))
    d = drc(PCB)
    spots = [(i['pos']['x'], i['pos']['y']) for u in d['unconnected_items'] for i in u['items']]
    board = pcbnew.LoadBoard(PCB)
    gone = 0
    for t in list(board.GetTracks()):
        if t.IsLocked():
            continue
        if t.Type() == pcbnew.PCB_VIA_T:
            segs = [(t.GetPosition(), t.GetPosition())]
        else:
            segs = [(t.GetStart(), t.GetEnd())]
        for s, e in segs:
            x0, y0, x1, y1 = (pcbnew.ToMM(v) for v in (s.x, s.y, e.x, e.y))
            dx, dy = x1 - x0, y1 - y0
            L = dx * dx + dy * dy
            near = False
            for sx, sy in spots:
                u = 0 if L == 0 else max(0, min(1, ((sx - x0) * dx + (sy - y0) * dy) / L))
                if math.hypot(sx - x0 - u * dx, sy - y0 - u * dy) < radius:
                    near = True
                    break
            if near:
                board.Remove(t)
                _KEEP.append(t)
                gone += 1
                break
    pcbnew.SaveBoard(PCB, board)
    print(f'ripped up {gone} tracks/vias within {radius} mm of {len(spots)} unconnected endpoints')


def stitch(pitch=1.5, clr=0.2, via_d=0.6, via_drill=0.3):
    """Add GND stitching vias on a grid wherever they clear all other-net copper and part bodies."""
    import math
    board = pcbnew.LoadBoard(PCB)
    gnd = board.FindNet('GND')
    obst = []      # (kind, data, netcode) in board-relative mm
    for fp in board.GetFootprints():
        b = fp.GetBoundingBox(False)
        for p in fp.Pads():
            b.Merge(p.GetBoundingBox())
        obst.append(('body', (pcbnew.ToMM(b.GetX()) - CX, pcbnew.ToMM(b.GetY()) - CY,
                              pcbnew.ToMM(b.GetRight()) - CX, pcbnew.ToMM(b.GetBottom()) - CY), -1))
        for p in fp.Pads():
            if p.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH:
                v = p.GetPosition()
                obst.append(('hole', (pcbnew.ToMM(v.x) - CX, pcbnew.ToMM(v.y) - CY,
                                      pcbnew.ToMM(p.GetDrillSize().x) / 2 + 0.5), -1))
    for t in board.GetTracks():
        if t.GetNetCode() == gnd.GetNetCode():
            continue
        if t.Type() == pcbnew.PCB_VIA_T:
            v = t.GetPosition()
            obst.append(('circle', (pcbnew.ToMM(v.x) - CX, pcbnew.ToMM(v.y) - CY, pcbnew.ToMM(t.GetWidth(pcbnew.F_Cu)) / 2), t.GetNetCode()))
        else:
            s, e = t.GetStart(), t.GetEnd()
            obst.append(('seg', (pcbnew.ToMM(s.x) - CX, pcbnew.ToMM(s.y) - CY, pcbnew.ToMM(e.x) - CX,
                                 pcbnew.ToMM(e.y) - CY, pcbnew.ToMM(t.GetWidth()) / 2), t.GetNetCode()))
    existing = [(pcbnew.ToMM(t.GetPosition().x) - CX, pcbnew.ToMM(t.GetPosition().y) - CY)
                for t in board.GetTracks() if t.Type() == pcbnew.PCB_VIA_T]

    def seg_dist(px, py, x0, y0, x1, y1):
        dx, dy = x1 - x0, y1 - y0
        L = dx * dx + dy * dy
        u = 0 if L == 0 else max(0, min(1, ((px - x0) * dx + (py - y0) * dy) / L))
        return math.hypot(px - x0 - u * dx, py - y0 - u * dy)

    r = via_d / 2
    added = 0
    h = HALF - 1.0
    n = int(h / pitch)
    for i in range(-n, n + 1):
        for j in range(-n, n + 1):
            x, y = i * pitch, j * pitch
            if abs(x) + abs(y) > 2 * h - CHAMFER or abs(x) > h or abs(y) > h:
                continue
            if 8.6 <= x <= 13.4 and -4.0 <= y <= 6.4:      # In2 VBUS_OUT island: keep it whole
                continue
            if x <= WEST_X + 0.6 and y >= SPLIT_Y - 0.8:   # battery variant: In2 VBUS_IN west strip: keep it whole
                continue
            if VBUS_FINGER[0] - 0.6 <= x <= VBUS_FINGER[2] + 0.6 and y >= VBUS_FINGER[1] - 0.6:   # ...and its south finger
                continue
            if any(math.hypot(x - ex, y - ey) < via_d + clr for ex, ey in existing):
                continue
            ok = True
            for kind, d, _ in obst:
                if kind == 'body':
                    if d[0] - r - clr < x < d[2] + r + clr and d[1] - r - clr < y < d[3] + r + clr:
                        ok = False
                elif kind == 'hole':
                    ok = math.hypot(x - d[0], y - d[1]) >= d[2] + r
                elif kind == 'circle':
                    ok = math.hypot(x - d[0], y - d[1]) >= d[2] + r + clr
                else:
                    ok = seg_dist(x, y, *d[:4]) >= d[4] + r + clr
                if not ok:
                    break
            if ok:
                v = pcbnew.PCB_VIA(board)
                v.SetPosition(pcbnew.VECTOR2I(mm(CX + x), mm(CY + y)))
                v.SetViaType(pcbnew.VIATYPE_THROUGH)
                v.SetWidth(mm(via_d))
                v.SetDrill(mm(via_drill))
                v.SetNet(gnd)
                board.Add(v)
                existing.append((x, y))
                added += 1
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(PCB, board)
    print(f'added {added} GND stitching vias')


def sync():
    """Copy part values, LCSC/Note fields and the not-fitted flag from netlist.json onto the routed board.
    For value-only changes: no footprint, net or copper is touched, so nothing needs re-routing."""
    import json
    nl = {p['ref']: p for p in json.load(open(os.path.join(HERE, 'netlist.json')))['parts']}
    board = pcbnew.LoadBoard(PCB)
    for fp in board.GetFootprints():
        p = nl.get(fp.GetReference())
        if not p:
            continue
        changed = []
        if fp.GetValue() != p['value']:
            changed.append(f"value {fp.GetValue()} -> {p['value']}")
            fp.SetValue(p['value'])
        for key in ('LCSC', 'Note'):
            val = p.get('lcsc' if key == 'LCSC' else 'note', '')
            if val and (not fp.HasField(key) or fp.GetFieldText(key) != val):
                changed.append(f"{key} -> {val}")
                fp.SetField(key, val)
                for f in fp.GetFields():
                    if f.GetName() == key:
                        f.SetVisible(False)
        if fp.IsDNP() != bool(p.get('dnp')):
            changed.append('not fitted' if p.get('dnp') else 'fitted')
            fp.SetDNP(bool(p.get('dnp')))
        if changed:
            print(f"  {fp.GetReference()}: {', '.join(changed)}")
    pcbnew.SaveBoard(PCB, board)


def finalize():
    """Bookkeeping so KiCad's schematic-parity check agrees with the generated board:
    label nets get the root-sheet slash, footprints carry LCSC/Note fields, mounting holes are board-only,
    and deliberately unconnected pins get the placeholder nets KiCad expects."""
    import json
    import re
    nl = json.load(open(os.path.join(HERE, 'netlist.json')))
    fields = {p['ref']: {'LCSC': p.get('lcsc', ''), 'Note': p.get('note', '')} for p in nl['parts']}
    power = {'GND', '+3V3', 'VBUS_IN', 'VMOT', 'VBUS_OUT', 'VSYS', 'VBAT'}
    board = pcbnew.LoadBoard(PCB)
    for name, ni in list(board.GetNetsByName().items()):
        nm = str(name)
        if nm and nm not in power and not nm.startswith('/') and not nm.startswith('unconnected-'):
            ni.SetNetname('/' + nm)
    for fp in board.GetFootprints():
        ref = fp.GetReference()
        if ref in fields:
            for key, val in fields[ref].items():
                if val:
                    fp.SetField(key, val)
            for f in fp.GetFields():
                if f.GetName() in ('LCSC', 'Note'):
                    f.SetVisible(False)
        elif ref.startswith('H'):
            fp.SetBoardOnly(True)
    pcbnew.SaveBoard(PCB, board)
    import subprocess
    import tempfile
    out = tempfile.NamedTemporaryFile(suffix='.json', delete=False).name
    subprocess.run([KCLI, 'pcb', 'drc', '--format', 'json', '--severity-all', '--schematic-parity', '-o', out, PCB],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    d = json.load(open(out))
    os.remove(out)
    board = pcbnew.LoadBoard(PCB)
    n = 0
    for s in d.get('schematic_parity', []):
        m = re.search(r'given by schematic \((unconnected-[^)]*\))\)', s['description'])
        pm = re.search(r'Pad (\S+) \[<no net>\] of (\S+) on', s['items'][0]['description'])
        if m and pm:
            ni = pcbnew.NETINFO_ITEM(board, m.group(1))
            board.Add(ni)
            for p in board.FindFootprintByReference(pm.group(2)).Pads():
                if p.GetNumber() == pm.group(1):
                    p.SetNet(ni)
                    n += 1
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(PCB, board)
    d = drc(PCB)
    print(f'finalize: {n} no-connect pads named; DRC {len(d["violations"])} violations, {len(d["unconnected_items"])} unconnected')


if __name__ == '__main__':
    {'prep': prep, 'import': do_import, 'cleanup': cleanup, 'cleanup1': cleanup_once, 'repass': repass_prep,
     'import2': lambda: do_import(R2_SES), 'stitch': stitch, 'ripup': ripup, 'finalize': finalize, 'sync': sync}[sys.argv[1]]()
    sys.stdout.flush()
    os._exit(0)     # battery variant: skip interpreter teardown, where KiCad 10.0.8 segfaults after the work is saved
