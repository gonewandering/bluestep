#!/bin/zsh
# Resume the pipeline after pass 1 (board already imported): pass 2 (planes), N GND-only passes, stitch, cleanup.
set -e
setopt pipefail
cd "$(dirname "$0")/.."
export BTSTEP_PCB=${BTSTEP_PCB:-$PWD/bt-step.kicad_pcb}
B=${BTSTEP_PCB%.kicad_pcb}
FR=$PWD/../../tools/freerouting/freerouting-2.5.0.jar
KPY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/3.9/bin/python3
JAVA=/opt/homebrew/opt/openjdk@25/bin/java
PASSES=${1:-60}
GND_PASSES=${2:-2}
route() {
  $JAVA -Djava.awt.headless=true -jar $FR --gui.enabled=false --router.autorouter.max_passes=$PASSES \
    --router.automatic_neckdown=true --router.fanout.ripup_allowed=true --router.fanout.max_escape_length_mm=4 \
    -de $1 -do $2 > $3 2>&1
  grep -E "Auto-routing stage completed" $3 | sed -E 's/.*final score/  router: final score/' | cut -c1-80
}
filter() { grep -v "assert\|^$\|memory leak" || true; }
cleanup() { $KPY gen/route_board.py cleanup 2>&1 | filter; }
echo "== pass 2 (planes)"
BTSTEP_PLANES=1 $KPY gen/route_board.py repass 2>&1 | filter
route $B.r2.dsn $B.r2.ses $B.fr2.log
$KPY gen/route_board.py import2 2>&1 | filter; cleanup
for i in $(seq 1 $GND_PASSES); do
  echo "== pass $((i + 2)) (GND plane only)"
  BTSTEP_PLANES=gnd $KPY gen/route_board.py repass 2>&1 | filter
  route $B.r2.dsn $B.r2.ses $B.fr$((i + 2)).log
  $KPY gen/route_board.py import2 2>&1 | filter; cleanup
done
echo "== stitching + cleanup"
$KPY gen/route_board.py stitch 2>&1 | filter
cleanup
