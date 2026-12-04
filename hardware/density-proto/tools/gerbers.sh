#!/bin/zsh
# Export Gerbers and Excellon drill files for JLCPCB and zip them into ../fab/.
# usage: gerbers.sh [board.kicad_pcb] [zip name]
#   defaults: ../pcb/density_proto.kicad_pcb, gerbers_density_proto.zip
# Layer set and options are the ones used for the ordered board (4 layers, no X2, drill maps
# and job file left out).
source "${0:A:h}/env.sh"
B="${1:-$PCB}"; Z="${2:-gerbers_density_proto.zip}"
G="$WORK/_gerbers"; rm -rf "$G"; mkdir -p "$G" "$FAB_DIR"
with_timeout 200 "$KICAD_CLI" pcb export gerbers --layers "F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,B.Paste,F.SilkS,B.SilkS,F.Mask,B.Mask,Edge.Cuts" --subtract-soldermask --no-x2 -o "$G/" "$B" 2>&1 | grep -v -i debug | tail -1
with_timeout 200 "$KICAD_CLI" pcb export drill --format excellon --excellon-separate-th --excellon-units mm --excellon-zeros-format decimal -o "$G/" "$B" 2>&1 | grep -v -i debug | tail -1
(cd "$G" && rm -f *.gbrjob && rm -f "$FAB_DIR/$Z" && zip -q -j "$FAB_DIR/$Z" * && ls | tr '\n' ' ')
rm -rf "$G"; echo; ls -la "$FAB_DIR"
