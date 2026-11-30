#!/usr/bin/env python3
"""Remove every routed (unlocked) track from the two inner layers, refill the zones and save.

The autorouter is allowed onto In2 for leftovers; on the battery variant it used that so freely that the
VMOT and VBUS_IN planes were cut into separate pieces. After this, run `route_board.py cleanup` (drops the
vias left dangling) and connect what is now open with maze_route.py, which stays on the outer layers.

Run with KiCad's bundled Python:  $KPY gen/strip_inner.py
"""
import os
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
PCB = os.environ.get('BTSTEP_PCB', os.path.join(os.path.dirname(HERE), 'bt-step-battery.kicad_pcb'))

board = pcbnew.LoadBoard(PCB)
zones = board.Zones()
keep = []
nets = set()
for t in list(board.GetTracks()):
    if t.Type() != pcbnew.PCB_VIA_T and not t.IsLocked() and t.GetLayer() in (pcbnew.In1_Cu, pcbnew.In2_Cu):
        nets.add(t.GetNetname())
        board.Remove(t)
        keep.append(t)
pcbnew.ZONE_FILLER(board).Fill(zones)
pcbnew.SaveBoard(PCB, board)
print(f'removed {len(keep)} inner-layer track segments from {len(nets)} nets: {sorted(nets)}')
sys.stdout.flush()
os._exit(0)
