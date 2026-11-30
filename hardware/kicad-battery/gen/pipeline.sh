#!/bin/zsh
# Full PCB pipeline:
#   place (with locked pre-routes) -> inner planes + DSN -> pass 1 -> import
#   -> pass 2 (planes) -> passes 3..N (GND plane only, so VBUS_IN/VMOT islands get real traces)
#   -> GND stitching vias -> dangling-via cleanup + DRC
# Usage: hardware/kicad/gen/pipeline.sh [passes_per_run] [extra_gnd_passes]
set -e
setopt pipefail
cd "$(dirname "$0")/.."
export BTSTEP_PCB=${BTSTEP_PCB:-$PWD/bt-step-battery.kicad_pcb}
B=${BTSTEP_PCB%.kicad_pcb}
FR=$PWD/../../tools/freerouting/freerouting-2.5.0.jar
KPY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/3.9/bin/python3
JAVA=/opt/homebrew/opt/openjdk@25/bin/java
PASSES=${1:-60}
GND_PASSES=${2:-2}
route() {  # $1 dsn, $2 ses, $3 log
  $JAVA -Djava.awt.headless=true -jar $FR --gui.enabled=false --router.autorouter.max_passes=$PASSES \
    --router.automatic_neckdown=true --router.fanout.ripup_allowed=true --router.fanout.max_escape_length_mm=4 \
    -de $1 -do $2 > $3 2>&1
  grep -E "Auto-routing stage completed" $3 | sed -E 's/.*final score/  router: final score/' | cut -c1-80
}
filter() { grep -v "assert\|^$\|memory leak" || true; }
cleanup() { $KPY gen/route_board.py cleanup 2>&1 | filter; }

if [ -z "$RESUME" ]; then    # RESUME=1 continues from a board that already has its first pass imported
$KPY gen/gen_board.py 2>&1 | grep -v "WARNING fixed" | filter
BTSTEP_PLANES=1 $KPY gen/route_board.py prep 2>&1 | filter
echo "== pass 1 (planes)"; route $B.dsn $B.ses $B.fr1.log
$KPY gen/route_board.py import 2>&1 | filter
fi
cleanup
echo "== pass 2 (planes)"
BTSTEP_PLANES=1 $KPY gen/route_board.py repass 2>&1 | filter
route $B.r2.dsn $B.r2.ses $B.fr2.log
$KPY gen/route_board.py import2 2>&1 | filter; cleanup
echo "== pass 3 (planes, leftovers may use In2)"
BTSTEP_PLANES=1 BTSTEP_INNER_SIGNALS=in2 $KPY gen/route_board.py repass 2>&1 | filter
route $B.r2.dsn $B.r2.ses $B.fr3.log
$KPY gen/route_board.py import2 2>&1 | filter; cleanup
for i in $(seq 1 $GND_PASSES); do
  echo "== pass $((i + 3)) (GND plane only, leftovers may use In2)"
  BTSTEP_PLANES=gnd BTSTEP_INNER_SIGNALS=in2 $KPY gen/route_board.py repass 2>&1 | filter
  route $B.r2.dsn $B.r2.ses $B.fr$((i + 3)).log
  $KPY gen/route_board.py import2 2>&1 | filter; cleanup
done
echo "== stitching + cleanup"
$KPY gen/route_board.py stitch 2>&1 | filter
cleanup
echo "== leftovers"
# Anything still unconnected: list it with kicad-cli pcb drc, then connect pad pairs with the maze router, e.g.
#   $KPY gen/maze_route.py R10.1:U6.5
echo "== finalize (schematic parity bookkeeping)"
$KPY gen/route_board.py finalize 2>&1 | filter
