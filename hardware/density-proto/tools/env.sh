# Shared settings for the shell scripts in this folder. Sourced, not run.
# Every value can be overridden from the environment; the defaults suit KiCad 10 on macOS.

TOOLS="${0:A:h}"                                   # this folder (zsh: absolute directory of the sourcing script)
BOARD_DIR="${TOOLS:h}"                             # hardware/density-proto
PCB_DIR="$BOARD_DIR/pcb"
FAB_DIR="${FAB_DIR:-$BOARD_DIR/fab}"           # set FAB_DIR to try an export without touching ../fab
PCB="${PCB:-$PCB_DIR/density_proto.kicad_pcb}"

KICAD_APP="${KICAD_APP:-/Applications/KiCad/KiCad.app}"
KICAD_CLI="${KICAD_CLI:-$KICAD_APP/Contents/MacOS/kicad-cli}"
# KiCad's bundled Python (it has the pcbnew module). Python.app, not bin/python3, so wx starts cleanly.
KICAD_PYTHON="${KICAD_PYTHON:-$KICAD_APP/Contents/Frameworks/Python.framework/Versions/3.9/Resources/Python.app/Contents/MacOS/Python}"

# kicad-cli can hang at start-up while it sets up the user's KiCad documents folder
# (~/Documents/KiCad). Pointing it at a private, otherwise empty folder avoids that.
export KICAD_DOCUMENTS_HOME="${KICAD_DOCUMENTS_HOME:-${TMPDIR:-/tmp}/density-kicad-user}"
mkdir -p "$KICAD_DOCUMENTS_HOME"

# Scratch folder for logs, DRC reports and intermediate boards.
WORK="${WORK:-${TMPDIR:-/tmp}/density-proto-work}"
mkdir -p "$WORK"

# Run a command with a time limit in seconds (macOS has no `timeout`).
with_timeout() { local s=$1; shift; perl -e 'alarm shift; exec @ARGV' "$s" "$@" < /dev/null; }
