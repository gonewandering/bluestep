#!/bin/zsh
# Plot one side of the board (as it is now) and crop to a window, enlarged.
# Usage: gen/zoom.sh OUTDIR SIDE X0 Y0 W H [LAYERS]   SIDE = B or F; window in mm from the board centre (top view).
#        LAYERS defaults to SIDE.Cu,SIDE.Fab,Edge.Cuts (for example In2.Cu,Edge.Cuts to look at a plane)
cd "$(dirname "$0")/.."
KCLI=/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli
OUT=$1; SIDE=$2; X0=$3; Y0=$4; W=$5; H=$6
LAYERS=${7:-$SIDE.Cu,$SIDE.Fab,Edge.Cuts}
$KCLI pcb export svg --mode-single --layers $LAYERS --page-size-mode 2 --exclude-drawing-sheet \
  --black-and-white -o $OUT/zoom_full.svg $PWD/bt-step-battery.kicad_pcb > /dev/null 2>&1
python3 - "$OUT" "$X0" "$Y0" "$W" "$H" <<'EOF'
import re, sys
out, x0, y0, w, h = sys.argv[1], *map(float, sys.argv[2:6])
t = open(out + '/zoom_full.svg').read()
m = re.search(r'viewBox="([\d.]+) ([\d.]+) ([\d.]+) ([\d.]+)"', t)
half = float(m.group(3)) / 2                    # the plot is the board's bounding box, centre in the middle
t = re.sub(r'width="[\d.]+mm" height="[\d.]+mm" viewBox="[^"]+"',
           f'width="{w * 20}mm" height="{h * 20}mm" viewBox="{x0 + half} {y0 + half} {w} {h}"', t, count=1)
open(out + '/zoom.svg', 'w').write(t)
EOF
rm -f $OUT/zoom.svg.png
qlmanage -t -s 1600 -o $OUT $OUT/zoom.svg > /dev/null 2>&1
echo ZOOM_DONE
