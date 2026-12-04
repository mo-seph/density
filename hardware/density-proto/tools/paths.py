"""Where things are, for the Python scripts in this folder. Paths are worked out from this file's
location; the environment variables below override them (the same names as in env.sh)."""
import os, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))            # hardware/density-proto/tools
BOARD_DIR = os.path.dirname(HERE)                            # hardware/density-proto
PROJ_DIR = os.path.join(BOARD_DIR, "pcb")                    # the KiCad project
FAB_DIR = os.environ.get("FAB_DIR", os.path.join(BOARD_DIR, "fab"))
NAME = "density_proto"
SCH = os.path.join(PROJ_DIR, f"{NAME}.kicad_sch")
PRO = os.path.join(PROJ_DIR, f"{NAME}.kicad_pro")
PCB = os.environ.get("PCB", os.path.join(PROJ_DIR, f"{NAME}.kicad_pcb"))

KICAD_APP = os.environ.get("KICAD_APP", "/Applications/KiCad/KiCad.app")
KICAD_CLI = os.environ.get("KICAD_CLI", f"{KICAD_APP}/Contents/MacOS/kicad-cli")
KICAD_SYMBOL_DIR = os.environ.get("KICAD_SYMBOL_DIR", f"{KICAD_APP}/Contents/SharedSupport/symbols")
WORK = os.environ.get("WORK", os.path.join(tempfile.gettempdir(), "density-proto-work"))
os.makedirs(WORK, exist_ok=True)
