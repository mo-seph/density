#!/bin/zsh
# Run KiCad's design rule check on the board and print a summary: violation counts by type,
# the first few of each kind (cosmetic silkscreen and library-mismatch warnings skipped),
# and the nets that still have unconnected items.
# usage: drc.sh [out.json] [extra kicad-cli args]      (default out: $WORK/drc.json)
#        PCB=/path/to/other.kicad_pcb drc.sh ...        to check another board
source "${0:A:h}/env.sh"
out="${1:-$WORK/drc.json}"; [[ $# -gt 0 ]] && shift
out="${out:A}"
with_timeout 240 "$KICAD_CLI" pcb drc --format json --severity-all "$@" -o "$out" "$PCB" 2>&1 | tail -2
python3 - "$out" <<'PY'
import json, collections, sys, re
d = json.load(open(sys.argv[1]))
v = d.get("violations", [])
c = collections.Counter((x["severity"], x["type"]) for x in v)
for k, n in c.most_common(): print(n, k)
skip = ("lib_footprint_issues", "lib_footprint_mismatch", "silk_overlap", "silk_over_copper", "silk_edge_clearance", "text_height", "text_thickness")
seen = collections.Counter()
for x in v:
    if x["type"] in skip: continue
    seen[x["type"]] += 1
    if seen[x["type"]] <= 6: print(" ", x["type"], "|", x["description"][:70], "|", [i["description"][:55] for i in x["items"]])
u = d.get("unconnected_items", [])
print("unconnected:", len(u))
nets = collections.Counter()
for x in u:
    for i in x["items"]:
        m = re.search(r"\[([^\]]+)\]", i["description"])
        if m: nets[m.group(1)] += 1; break
print(nets.most_common(12))
PY
