"""Call KiCAD-MCP-Server's command handlers directly as a Python library (no server, no client).
Used by gen1-gen4 for project/symbol creation, schematic wiring, schematic->board sync and autorouting.
Set KICAD_MCP_SERVER_PYTHON to the `python` folder of a KiCAD-MCP-Server checkout
(https://github.com/mixelpixx/KiCAD-MCP-Server); default ~/Applications/KiCAD-MCP-Server/python."""
import sys, json, logging, os
sys.path.insert(0, os.environ.get("KICAD_MCP_SERVER_PYTHON", os.path.expanduser("~/Applications/KiCAD-MCP-Server/python")))
logging.disable(logging.CRITICAL)
_real_stdout = sys.stdout
sys.stdout = open(os.devnull, "w")
from kicad_interface import KiCADInterface
_iface = KiCADInterface()
sys.stdout = _real_stdout
def run(cmd, params=None, quiet=False):
    so = sys.stdout; sys.stdout = open(os.devnull, "w")
    try:
        r = _iface.handle_command(cmd, params or {})
    finally:
        sys.stdout = so
    if not quiet and not (isinstance(r, dict) and r.get("success", True)):
        print("FAIL", cmd, json.dumps(r)[:600])
    return r
