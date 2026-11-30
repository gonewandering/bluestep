#!/bin/zsh
# ERC on the schematic and DRC (with schematic parity) on the board; prints a summary and the first items of each kind.
# Usage: gen/check.sh [max_items_per_kind]
cd "$(dirname "$0")/.."
KCLI=/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli
N=${1:-6}
$KCLI sch erc --format json --severity-all -o erc.json bt-step-battery.kicad_sch > /dev/null 2>&1
$KCLI pcb drc --format json --severity-all --schematic-parity -o drc.json bt-step-battery.kicad_pcb > /dev/null 2>&1
python3 - "$N" <<'EOF'
import json, sys
from collections import Counter, defaultdict
n = int(sys.argv[1])
erc = json.load(open('erc.json'))
viol = [v for s in erc.get('sheets', []) for v in s.get('violations', [])]
print('ERC:', len(viol), dict(Counter((v['severity'], v['type']) for v in viol)))
for v in viol[:n]:
    print('   ', v['severity'], v['type'], '|', v['description'], '|', '; '.join(i['description'] for i in v['items'])[:150])
drc = json.load(open('drc.json'))
for key in ('violations', 'unconnected_items', 'schematic_parity'):
    items = drc.get(key, [])
    print(f'DRC {key}:', len(items), dict(Counter((v['severity'], v['type']) for v in items)))
    seen = defaultdict(int)
    for v in items:
        if seen[v['type']] >= n:
            continue
        seen[v['type']] += 1
        where = '; '.join('{} @({:.2f},{:.2f})'.format(i['description'][:60], i['pos']['x'] - 100, i['pos']['y'] - 100)
                          for i in v['items'])
        print('   ', v['severity'], v['type'], '|', v['description'][:70], '|', where[:230])
EOF
