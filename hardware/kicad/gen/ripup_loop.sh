#!/bin/zsh
# Local rip-up and reroute until KiCad reports no unconnected items (or N rounds).
# Usage: hardware/kicad/gen/ripup_loop.sh [rounds] [radius_mm]
set -e
setopt pipefail
cd "$(dirname "$0")/.."
export BTSTEP_PCB=${BTSTEP_PCB:-$PWD/bt-step.kicad_pcb}
B=${BTSTEP_PCB%.kicad_pcb}
FR=$PWD/../../tools/freerouting/freerouting-2.5.0.jar
KPY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/3.9/bin/python3
JAVA=/opt/homebrew/opt/openjdk@25/bin/java
ROUNDS=${1:-5}
export BTSTEP_RIPUP_R=${2:-2.0}
filter() { grep -v "assert\|^$\|memory leak" || true; }
for i in $(seq 1 $ROUNDS); do
  echo "== rip-up round $i (radius $BTSTEP_RIPUP_R mm)"
  $KPY gen/route_board.py ripup 2>&1 | filter
  BTSTEP_PLANES=gnd $KPY gen/route_board.py repass 2>&1 | filter
  $JAVA -Djava.awt.headless=true -jar $FR --gui.enabled=false --router.autorouter.max_passes=60 \
    --router.automatic_neckdown=true --router.fanout.ripup_allowed=true -de $B.r2.dsn -do $B.r2.ses > $B.rip$i.log 2>&1
  grep -E "Auto-routing stage completed" $B.rip$i.log | sed -E 's/.*final score/  router: final score/' | cut -c1-80
  $KPY gen/route_board.py import2 2>&1 | filter
  out=$($KPY gen/route_board.py cleanup 2>&1 | filter)
  echo "$out" | tail -1
  cp $BTSTEP_PCB ${B}.round$i.kicad_pcb
  if echo "$out" | tail -1 | grep -q "unconnected: 0$"; then echo "== fully routed"; break; fi
  export BTSTEP_RIPUP_R=$(python3 -c "print(round($BTSTEP_RIPUP_R + 0.5, 1))")
done
echo "== stitching + cleanup"
$KPY gen/route_board.py stitch 2>&1 | filter
$KPY gen/route_board.py cleanup 2>&1 | filter | tail -1
