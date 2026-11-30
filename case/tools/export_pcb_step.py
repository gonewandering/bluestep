#!/usr/bin/env python3
"""Export the assembled board as a STEP file for the case model: case/ref/bt-step_pcb.step

Run with KiCad's bundled Python:
  /Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/3.9/bin/python3 case/tools/export_pcb_step.py

The board file is not changed. Some 3D models in hardware/kicad/lib sit offset from their footprints
(they came from EasyEDA centred on the model, not on the pads), so this script corrects them on a
temporary copy before exporting. Each correction below was worked out from the pad positions and the
body outline of KiCad's own footprint for the same part:

  J1, J2  USB-C        model 2.47 mm too far inboard; the real mouth is flush with the board edge
  J3      JST-PH       model 2.9 mm too far inboard; the real mouth is 0.8 mm inside the edge
  J4      JST-SH       model 1.0 mm off sideways and 0.52 mm too far inboard
  U3      MT6701       model sunk 0.75 mm into the board
  C10     47 uF        model is the 7.7 mm can; the fitted part (EEH-ZA1V470P) is 5.8 mm. Left out here;
                       the case script draws it at the right height.

STEP axes: origin at the board centre, +X = KiCad +x, +Y = KiCad -y, board underside at z = 0.
"""
import os
import subprocess
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
KDIR = os.path.join(ROOT, 'hardware', 'kicad')
SRC = os.path.join(KDIR, 'bt-step.kicad_pcb')
OUT = os.path.join(ROOT, 'case', 'ref', 'bt-step_pcb.step')
KCLI = '/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli'

# model offset to ADD, in the footprint's own 3D frame (mm): x right, y up, z away from the board
OFFSET = {
    'J1': (0.0, -2.47, 0.0),
    'J2': (0.0, -2.47, 0.0),
    'J3': (0.0, 2.9, 0.0),
    'J4': (-1.0, -0.52, 0.0),
    'U3': (0.0, 0.0, 0.75),
}
DROP = ('C10',)


def main():
    board = pcbnew.LoadBoard(SRC)
    for fp in board.GetFootprints():
        ref = fp.GetReference()
        models = fp.Models()
        if ref in DROP:
            models.clear()
        elif ref in OFFSET and len(models):
            dx, dy, dz = OFFSET[ref]
            o = models[0]
            m = pcbnew.FP_3DMODEL()
            m.m_Filename, m.m_Scale, m.m_Rotation, m.m_Show = o.m_Filename, o.m_Scale, o.m_Rotation, o.m_Show
            m.m_Offset = pcbnew.VECTOR3D(o.m_Offset.x + dx, o.m_Offset.y + dy, o.m_Offset.z + dz)
            models.clear()
            models.push_back(m)
    # the temporary board has to sit beside the real one so ${KIPRJMOD} still finds lib/btstep.3dshapes
    tmp = os.path.join(KDIR, 'bt-step_board.kicad_pcb')
    if os.path.exists(tmp):
        raise SystemExit(tmp + ' already exists; remove it first')
    try:
        pcbnew.SaveBoard(tmp, board)
        os.makedirs(os.path.dirname(OUT), exist_ok=True)
        subprocess.run([KCLI, 'pcb', 'export', 'step', '--subst-models', '--no-dnp', '--user-origin', '100x100mm',
                        '-f', '-o', OUT, tmp], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    finally:
        for f in (tmp, tmp[:-len('.kicad_pcb')] + '.kicad_prl', tmp[:-len('.kicad_pcb')] + '.kicad_pro'):
            if os.path.exists(f):
                os.remove(f)
    print('wrote', OUT, os.path.getsize(OUT), 'bytes')


if __name__ == '__main__':
    sys.exit(main())
