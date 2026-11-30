#!/usr/bin/env python3
"""Remove every unlocked track and via of the named nets, refill the zones and save (so they can be re-routed
in a better order with maze_route.py). Scripted copper from placement.py is locked and stays.

Run with KiCad's bundled Python:  $KPY gen/ripnet.py CHG_QON CHG_TS ...     (net names without the leading slash)
"""
import os
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
PCB = os.environ.get('BTSTEP_PCB', os.path.join(os.path.dirname(HERE), 'bt-step-battery.kicad_pcb'))

want = {n.lstrip('/') for n in sys.argv[1:]}
board = pcbnew.LoadBoard(PCB)
zones = board.Zones()
keep = []
count = {}
for t in list(board.GetTracks()):
    name = t.GetNetname().lstrip('/')
    if name in want and not t.IsLocked():
        board.Remove(t)
        keep.append(t)
        count[name] = count.get(name, 0) + 1
pcbnew.ZONE_FILLER(board).Fill(zones)
pcbnew.SaveBoard(PCB, board)
print('ripped up:', ', '.join(f'{n} ({c})' for n, c in sorted(count.items())) or 'nothing')
sys.stdout.flush()
os._exit(0)
