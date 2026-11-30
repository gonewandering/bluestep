#!/bin/zsh
# Placement iteration aid: rebuild the schematic and the unrouted board, list placement warnings and the pads
# of the named parts, and plot both sides (copper + outlines) as PNGs. The bottom view is NOT mirrored, so its
# x axis matches placement.py (text reads backwards).
# Usage: gen/preview.sh OUTDIR [REF ...]        (set SKIP_BUILD=1 to plot the board as it is)
cd "$(dirname "$0")/.."
KPY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/3.9/bin/python3
KCLI=/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli
OUT=${1:-.}
shift
PCB=$PWD/bt-step-battery.kicad_pcb
if [ -z "$SKIP_BUILD" ]; then
  ../../.venv/bin/python gen/gen_schematic.py || exit 1
  if [ $# -gt 0 ]; then
    $KPY gen/gen_board.py --pads "$@" 2>&1 | grep -v "assert\|^$\|memory leak"
  else
    $KPY gen/gen_board.py 2>&1 | grep -v "assert\|^$\|memory leak"
  fi
fi
for side in B F; do
  $KCLI pcb export svg --mode-single --layers $side.Cu,$side.Fab,$side.CrtYd,Edge.Cuts --page-size-mode 2 \
    --exclude-drawing-sheet --black-and-white -o $OUT/bat_$side.svg $PCB > /dev/null 2>&1
  qlmanage -t -s 2000 -o $OUT $OUT/bat_$side.svg > /dev/null 2>&1
done
echo PREVIEW_DONE
