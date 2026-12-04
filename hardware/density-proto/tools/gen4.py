"""Autoroute the board with Freerouting, through KiCAD-MCP-Server's autoroute command.
usage: gen4.py <max passes> <timeout s>
With STRIP_GND=1 the ground plane and all ground pins except those in gnd_keep.json are taken out of
the design handed to the router (the planes and stitching vias connect ground afterwards).
Freerouting's own pass limit only works with its GUI enabled, so this needs a desktop session."""
import sys, json, subprocess, os
from kmcp import run
import commands.freerouting as fr
from paths import HERE, PCB, WORK
LIVE = os.path.join(WORK, "fr_live.log")      # Freerouting's output, readable while it runs
_orig = subprocess.run
def _patched(cmd, *a, **k):
    if isinstance(cmd, (list, tuple)) and "-de" in cmd:
        if os.environ.get("STRIP_GND"):
            dsn = cmd[list(cmd).index("-de") + 1]
            txt = open(dsn).read()
            def drop(txt, start_token):
                while True:
                    i = txt.find(start_token)
                    if i < 0: return txt
                    depth = 0; j = i
                    while True:
                        if txt[j] == "(": depth += 1
                        elif txt[j] == ")":
                            depth -= 1
                            if depth == 0: break
                        j += 1
                    txt = txt[:i] + txt[j + 1:]
            keep = set(json.load(open(HERE + "/gnd_keep.json")))
            txt = drop(txt, "(plane GND (polygon In2.Cu")
            i = txt.find("(net GND")
            j = txt.find("(pins", i); kk = txt.find(")", j)
            pins = [p for p in txt[j + 5:kk].split() if p in keep]
            txt = txt[:j] + "(pins " + " ".join(pins) + txt[kk:]
            print("router gets", len(pins), "GND pins", flush=True)
            open(dsn, "w").write(txt)
            
        cmd = [c for c in cmd if c != "--gui.enabled=false"]      # the pass limit only works with the GUI enabled
        with open(LIVE, "w") as log:
            log.write(" ".join(map(str, cmd)) + "\n"); log.flush()
            p = subprocess.Popen(list(cmd), stdout=log, stderr=subprocess.STDOUT)
            try:
                p.wait(timeout=k.get("timeout"))
            except subprocess.TimeoutExpired:
                p.kill(); raise
        return subprocess.CompletedProcess(cmd, p.returncode, open(LIVE).read(), "")
    return _orig(cmd, *a, **k)
fr.subprocess.run = _patched
r = run("open_project", {"filename": PCB})
print("open:", r.get("success"), flush=True)
r = run("autoroute", {"boardPath": PCB, "maxPasses": int(sys.argv[1]), "timeout": int(sys.argv[2]), "keepArtifacts": False})
print(json.dumps({k:v for k,v in r.items() if k not in ("stdout","log","freerouting_stdout")})[:1500])
