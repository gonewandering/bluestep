#!/bin/zsh
# Build the unrouted board with its inner planes and run DRC on it: catches mistakes in the scripted copper
# (clearances, shorts, bad pads, overlapping zones) before spending time on the autorouter.
# Usage: gen/prep_check.sh [max_items_per_kind]
cd "$(dirname "$0")/.."
export BTSTEP_PCB=$PWD/bt-step-battery.kicad_pcb
KPY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/3.9/bin/python3
filter() { grep -v "assert\|^$\|memory leak" || true; }
../../.venv/bin/python gen/gen_schematic.py || exit 1
$KPY gen/gen_board.py 2>&1 | filter
BTSTEP_PLANES=1 $KPY gen/route_board.py prep 2>&1 | filter
gen/check.sh ${1:-8} | grep -v "^    .*\(via_dangling\|silk_edge\|unconnected_items\|field_mismatch\|net_conflict\|extra_footprint\)"
