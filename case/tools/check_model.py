"""Headless build and fit check of the BT-Step model with FreeCAD. No Fusion needed.

  /Applications/FreeCAD.app/Contents/Resources/bin/freecadcmd case/tools/check_model.py

Builds the same solids as the Fusion script (both read case/fusion/BTStepCase/btstep_model.py), places the
board's STEP file, then reports every overlap between parts and the tightest gaps around the cover.
Writes to case/exports/check/: report.txt, meshes.npz (for preview.py) and STEP/STL copies of the parts.
"""
import json
import math
import os
import sys

import FreeCAD as App
import Import
import Part

HERE = os.path.dirname(os.path.abspath(__file__)) if '__file__' in globals() else os.getcwd()
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
if not os.path.isdir(os.path.join(ROOT, 'case')):
    ROOT = '/Users/lindsay/Projects/bt-step'
sys.path.insert(0, os.path.join(ROOT, 'case', 'fusion', 'BTStepCase'))
import btstep_model as M  # noqa: E402

OUT = os.path.join(ROOT, 'case', 'exports', 'check')
STEP = os.path.join(ROOT, 'case', 'ref', 'bt-step_pcb.step')


class FreeCADKernel:
    @staticmethod
    def obox(c, ex, ey, lx, ly, lz):
        ex, ey = App.Vector(*ex), App.Vector(*ey)
        ez = ex.cross(ey)
        b = Part.makeBox(lx, ly, lz, App.Vector(-lx / 2.0, -ly / 2.0, -lz / 2.0))
        m = App.Matrix(ex.x, ey.x, ez.x, c[0], ex.y, ey.y, ez.y, c[1], ex.z, ey.z, ez.z, c[2], 0, 0, 0, 1)
        b.transformShape(m)
        return b

    @staticmethod
    def cyl(p0, p1, r):
        a, b = App.Vector(*p0), App.Vector(*p1)
        return Part.makeCylinder(r, (b - a).Length, a, b - a)

    @staticmethod
    def union(a, b):
        return a.fuse(b).removeSplitter()

    @staticmethod
    def cut(a, b):
        return a.cut(b)

    @staticmethod
    def common(a, b):
        return a.common(b)


def load_board(gap):
    doc = App.newDocument('pcb')
    Import.insert(STEP, 'pcb')
    items = []
    for o in doc.Objects:
        if not (hasattr(o, 'Shape') and o.TypeId.startswith('Part::')) or o.Shape.isNull():
            continue
        sh = o.Shape.copy()
        sh.Placement = o.getGlobalPlacement()
        sh.translate(App.Vector(0, 0, gap))
        if not sh.Solids:
            continue                      # logo and marking faces
        col = None
        try:
            col = tuple(int(255 * c) for c in o.ViewObject.ShapeColor[:3]) if o.ViewObject else None
        except Exception:
            pass
        items.append(dict(name=o.Label, solid=sh, colour=col))
    return items


def bb_overlap(a, b, margin=0.0):
    A, B = a.BoundBox, b.BoundBox
    return not (A.XMax + margin < B.XMin or B.XMax + margin < A.XMin or A.YMax + margin < B.YMin or
                B.YMax + margin < A.YMin or A.ZMax + margin < B.ZMin or B.ZMax + margin < A.ZMin)


def main():
    os.makedirs(OUT, exist_ok=True)
    p, d = M.P, M.derived(M.P)
    K = FreeCADKernel()
    lines = list(M.summary())
    lines.append('')
    for ok, m in M.checks(p, d):
        lines.append(('PASS ' if ok else 'FAIL ') + m)

    parts = M.parts(K)
    board = load_board(p['pcb_gap'])
    lines.append('')
    lines.append(f'{len(parts)} modelled solids, {len(board)} solids in the board file')
    for q in parts:
        s = q['solid']
        b = s.BoundBox
        lines.append(f"  {q['comp']:20s} {q['name']:28s} vol {s.Volume:9.1f} mm3  x[{b.XMin:6.2f},{b.XMax:6.2f}] "
                     f"y[{b.YMin:6.2f},{b.YMax:6.2f}] z[{b.ZMin:6.2f},{b.ZMax:6.2f}]  valid={s.isValid()}")

    # ---- overlaps
    lines.append('')
    lines.append('Overlaps (mm3):')
    allp = [(q['comp'] + ' / ' + q['name'], q['solid'], q['comp']) for q in parts] + \
           [('PCB / ' + b['name'], b['solid'], 'PCB') for b in board]
    found = 0
    for i in range(len(allp)):
        for j in range(i + 1, len(allp)):
            na, sa, ca = allp[i]
            nb, sb, cb = allp[j]
            if ca == cb or not bb_overlap(sa, sb):
                continue
            try:
                v = sa.common(sb).Volume
            except Exception as e:
                lines.append(f'  ?? {na} x {nb}: {e}')
                continue
            if v > 0.005:
                found += 1
                lines.append(f'  {v:8.3f}  {na}  x  {nb}')
    if not found:
        lines.append('  none')

    # ---- tightest gaps around the printed cover
    cover = next(q['solid'] for q in parts if q['name'] == 'Cover')
    lines.append('')
    lines.append('Gaps from the cover to its neighbours (mm, the 14 smallest):')
    gaps = []
    for name, s, comp in allp:
        if name.endswith('/ Cover') or not bb_overlap(cover, s, 1.5):
            continue
        try:
            dist = cover.distToShape(s)[0]
        except Exception:
            continue
        gaps.append((dist, name))
    for dist, name in sorted(gaps)[:14]:
        lines.append(f'  {dist:6.3f}  {name}')

    # ---- print facts
    lines.append('')
    b = cover.BoundBox
    lines.append(f'Cover: {b.XLength:.1f} x {b.YLength:.1f} x {b.ZLength:.1f} mm, {cover.Volume / 1000.0:.2f} cm3 '
                 f'(about {cover.Volume / 1000.0 * 1.07:.1f} g in ASA), one solid: {len(cover.Solids) == 1}')

    open(os.path.join(OUT, 'report.txt'), 'w').write('\n'.join(lines) + '\n')
    print('\n'.join(lines))

    # ---- meshes for preview.py, and CAD copies
    import numpy as np
    tris, cols, groups = [], [], []
    for q in parts:
        v, f = q['solid'].tessellate(0.08)
        tris.append(np.array([[tuple(v[i]) for i in t] for t in f], dtype=np.float32))
        cols.append(M.COLOURS[q['colour']])
        groups.append(q['comp'])
    for bd in board:
        v, f = bd['solid'].tessellate(0.15)
        if not f:
            continue
        tris.append(np.array([[tuple(v[i]) for i in t] for t in f], dtype=np.float32))
        name = bd['name']
        col = (28, 96, 56) if name.endswith('_PCB') else (bd['colour'] or (90, 90, 96))
        cols.append(col)
        groups.append('PCB')
    np.savez_compressed(os.path.join(OUT, 'meshes.npz'), n=len(tris), cols=np.array(cols, dtype=np.uint8),
                        groups=np.array(groups), **{f't{i}': t for i, t in enumerate(tris)})
    cover.exportStl(os.path.join(OUT, 'bt-step_cover.stl'))
    next(q['solid'] for q in parts if q['name'] == 'Spacer 1').exportStl(os.path.join(OUT, 'bt-step_spacer_x4.stl'))
    Part.makeCompound([q['solid'] for q in parts] + [b['solid'] for b in board]).exportStep(os.path.join(OUT, 'bt-step_assembly.step'))
    print('wrote', OUT)


main()
