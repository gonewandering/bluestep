#!/usr/bin/env python3
"""Export JLCPCB fabrication + assembly files from bt-step-battery.kicad_pcb (battery variant).

Writes hardware/kicad-battery/fab/:
  bt-step-battery_gerbers.zip   Gerbers (4 copper, mask, paste, silk, edge) + Excellon drills (PTH/NPTH)
  bt-step-battery_bom_jlc.csv   Comment, Designator, Footprint, LCSC Part #
  bt-step-battery_cpl_jlc.csv   Designator, Mid X, Mid Y, Layer, Rotation

Run with any python3 (uses kicad-cli). Bottom-side rotations are mirrored for JLCPCB (see the CPL section).
Still check JLC's placement preview on both sides before ordering.
"""
import csv
import json
import os
import subprocess
import zipfile
from collections import defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
KDIR = os.path.dirname(HERE)
PCB = os.path.join(KDIR, 'bt-step-battery.kicad_pcb')
NAME = 'bt-step-battery'
FAB = os.path.join(KDIR, 'fab')
GERB = os.path.join(FAB, 'gerbers')
KCLI = '/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli'
LAYERS = 'F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,B.Paste,F.SilkS,B.SilkS,F.Mask,B.Mask,Edge.Cuts'


def run(*args):
    subprocess.run([KCLI, *args], check=True, stdout=subprocess.DEVNULL)


def main():
    os.makedirs(GERB, exist_ok=True)
    for f in os.listdir(GERB):
        os.remove(os.path.join(GERB, f))
    run('pcb', 'export', 'gerbers', '--layers', LAYERS, '--subtract-soldermask', '--check-zones', '-o', GERB + '/', PCB)
    run('pcb', 'export', 'drill', '--format', 'excellon', '--excellon-units', 'mm', '--excellon-separate-th',
        '--generate-map', '--map-format', 'pdf', '-o', GERB + '/', PCB)
    zpath = os.path.join(FAB, NAME + '_gerbers.zip')
    with zipfile.ZipFile(zpath, 'w', zipfile.ZIP_DEFLATED) as z:
        for f in sorted(os.listdir(GERB)):
            if not f.endswith('.pdf'):
                z.write(os.path.join(GERB, f), f)

    # placement
    raw = os.path.join(FAB, 'pos_raw.csv')
    run('pcb', 'export', 'pos', '--format', 'csv', '--units', 'mm', '--side', 'both', '-o', raw, PCB)
    nl = json.load(open(os.path.join(HERE, 'netlist.json')))
    parts = {p['ref']: p for p in nl['parts']}
    rows = []
    with open(raw) as f:
        for r in csv.DictReader(f):
            ref = r['Ref']
            if ref not in parts or parts[ref].get('dnp'):      # mounting holes etc., and parts not fitted
                continue
            top = r['Side'].lower() == 'top'
            rot = float(r['Rot']) % 360.0
            if not top:
                # JLCPCB reads bottom-side rotation mirrored. With KiCad's raw value its placement preview showed every
                # bottom part at 0 or 180 degrees turned half round (U5, U6, U7, D2), while parts at 90 were right.
                rot = (180.0 - rot) % 360.0
            rows.append({'Designator': ref, 'Mid X': f"{float(r['PosX']):.4f}mm", 'Mid Y': f"{float(r['PosY']):.4f}mm",
                         'Layer': 'Top' if top else 'Bottom', 'Rotation': f"{rot:.1f}"})
    os.remove(raw)
    with open(os.path.join(FAB, NAME + '_cpl_jlc.csv'), 'w', newline='') as f:
        w = csv.DictWriter(f, fieldnames=['Designator', 'Mid X', 'Mid Y', 'Layer', 'Rotation'])
        w.writeheader()
        w.writerows(sorted(rows, key=lambda r: r['Designator']))

    # BOM grouped by LCSC part
    # one line per LCSC part number: JLCPCB rejects the same part on two lines (e.g. '10k' and '10k 1%')
    groups = defaultdict(list)
    for p in nl['parts']:
        if not p.get('dnp'):
            groups[(p['lcsc'], p['footprint'].split(':')[1])].append(p)
    def refkey(r):
        return (''.join(c for c in r if c.isalpha()), int(''.join(c for c in r if c.isdigit()) or 0))
    with open(os.path.join(FAB, NAME + '_bom_jlc.csv'), 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['Comment', 'Designator', 'Footprint', 'LCSC Part #'])
        for (lcsc, fp), parts in sorted(groups.items(), key=lambda kv: refkey(min((q['ref'] for q in kv[1]), key=refkey))):
            vals = sorted({q['value'] for q in parts}, key=len)
            w.writerow([' / '.join(vals), ','.join(sorted((q['ref'] for q in parts), key=refkey)), fp, lcsc])
    print(f'wrote {zpath} ({len(os.listdir(GERB))} files), BOM ({len(groups)} lines), CPL ({len(rows)} parts)')


if __name__ == '__main__':
    main()
