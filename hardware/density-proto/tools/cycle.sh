#!/bin/zsh
# One place -> route -> pour -> finish -> check cycle on the board, as used while laying it out.
# usage: cycle.sh <tag> [router passes]
#   Starts from $BASE (default $WORK/base.kicad_pcb): the board straight after `gen3.py --sync`,
#   i.e. footprints imported from the schematic but not yet placed. Copy it there first.
#   Overwrites ../pcb/density_proto.kicad_pcb and edits the net-class clearance in
#   ../pcb/density_proto.kicad_pro (0.15 mm while routing, 0.14 mm for the finishing passes).
#   Intermediate boards, logs and DRC reports go to $WORK.
source "${0:A:h}/env.sh"
tag=${1:?usage: cycle.sh <tag> [router passes]}
BASE="${BASE:-$WORK/base.kicad_pcb}"
[[ -f "$BASE" ]] || { echo "no base board at $BASE (see the usage notes at the top of this script)"; exit 1; }
PRO="$PCB_DIR/density_proto.kicad_pro"
clearance() { python3 -c "
import json, sys
p = sys.argv[1]; d = json.load(open(p))
for c in d['net_settings']['classes']: c['clearance'] = float(sys.argv[2])
json.dump(d, open(p, 'w'), indent=2)" "$PRO" "$1"; }
cd "$WORK"

clearance 0.15
cp "$BASE" "$PCB"
"$KICAD_PYTHON" -u "$TOOLS/gen3.py" > gen3.log 2>&1 || { echo "place failed"; tail -3 gen3.log; exit 1; }
"$KICAD_PYTHON" -u "$TOOLS/ledstub.py" 2>&1 | grep -E "stubs|Error|assert"
cp "$PCB" "$WORK/placed_$tag.kicad_pcb"
rm -f gen4.log fr_live.log
STRIP_GND=1 "$KICAD_PYTHON" -u "$TOOLS/gen4.py" ${2:-25} 900 > gen4.log 2>&1
grep -o '"message": "[^"]*"' gen4.log | tail -1; grep -o 'pass #[0-9]* .*unrouted)' fr_live.log | tail -1 | sed -E "s/on board '[0-9a-f]*' was completed in//" | cut -c1-90
cp "$PCB" "$WORK/routed_$tag.kicad_pcb"
"$KICAD_PYTHON" -u "$TOOLS/ledstub.py" 2>&1 | grep -E "stubs|Error|assert"
clearance 0.14
"$KICAD_PYTHON" -u "$TOOLS/gen6.py" > gen6.log 2>&1; grep -v -E "Debug|memory leak|wxApp" gen6.log | tail -2 | head -1
D="$WORK/drc_$tag.json"
for n in 1 2 3; do
  "$TOOLS/drc.sh" "$D" > /dev/null
  "$KICAD_PYTHON" -u "$TOOLS/finish2.py" repair "$D" 2>&1 | grep -E "removed"
  "$KICAD_PYTHON" -u "$TOOLS/finish2.py" all 2>&1 | grep -v -E "Debug|wxApp|memory leak|^  joined" | cut -c1-400
  "$TOOLS/drc.sh" "$D" | grep -E "^unconnected|^[0-9]+ \('error'"
  left=$(python3 -c "import json, sys; d=json.load(open(sys.argv[1])); print(len(d['unconnected_items'])+sum(1 for v in d['violations'] if v['type'] in ('shorting_items','clearance','tracks_crossing','hole_clearance')))" "$D")
  echo "finishing pass $n: $left problem(s) left"
  [ "$left" = "0" ] && break
done
"$TOOLS/drc.sh" "$D" | grep -v -E "silk|^Saved"
echo CYCLE_DONE
