# Scripts that made the 125 x 130 prototype

These scripts generated the prototype's KiCad project (`../pcb/`) and its manufacturing files
(`../fab/`). They are kept so the process can be read, reused for a similar board, and so the
export steps can be rerun. They are working scripts, not a polished tool.

## Read this first: rerunning the generators does not give you the ordered board

The board that was ordered is `../pcb/density_proto.kicad_pcb` as checked in. It is the output
of the generator chain below **plus several rounds of review fixes that were made with one-off
edit scripts and by hand afterwards**, which are not in this folder. Among them (see
`../README.md`, "Design and review" and "Known issues"):

- supply tracks widened, mounting-lug pads tied to ground, extra ground vias by small parts;
- copper keepouts round the mounting holes, a track moved away from hole H5;
- about 500 ground stitching vias, duplicate track segments removed, dead-end copper trimmed;
- silkscreen: board name and date, test-point labels, thicker lines, references moved;
- the fader footprint's lug hole changed to a 2.1 x 2.9 mm slot (`gen1.py` still writes the
  original round hole);
- the schematic redrawn by `gen_schematic.py` and its pots, fader and encoder switched to
  symbols with a grounded mounting pin.

So: **do not run `gen1.py`-`gen4.py`, `gen6.py`, `finish2.py`, `ledstub.py` or `cycle.sh` on
the checked-in project** unless you mean to start the layout again. They overwrite the board,
the schematic and the project's own footprint and symbol libraries. (`gen1.py --fresh` deletes
the whole `../pcb/` folder first.) Use them as a starting point for a new revision, then expect
to review and fix the result as the board README describes.

The export steps are safe and do reproduce the ordered files from the checked-in board (checked
with KiCad 10.0.8): `gerbers.sh` gives the same Gerber and drill files as
`../fab/gerbers_density_proto.zip` apart from the creation dates, and `gen5.py` writes a
`bom_jlcpcb.csv` and `cpl_jlcpcb.csv` identical to the ones in `../fab/`. Set `FAB_DIR` to try
them without touching `../fab/`.

## What you need

- **KiCad 10** (made with 10.0.x on macOS). The Python scripts that `import pcbnew` must run
  under KiCad's bundled Python, not the system one. Defaults assume the macOS app in
  `/Applications`; override with the variables below.
- For `gen1.py`-`gen4.py` only: a checkout of
  [KiCAD-MCP-Server](https://github.com/mixelpixx/KiCAD-MCP-Server), used here as a Python
  library (no server involved) for creating the project and symbols, wiring the schematic,
  syncing schematic to board and running Freerouting. `kmcp.py` loads it from
  `KICAD_MCP_SERVER_PYTHON`. The board was made with its commit `1d204fe` (October 2026);
  `gen4.py` patches that version's Freerouting call, so other versions may need changes.
- For `gen4.py`: Freerouting (as KiCAD-MCP-Server expects it) and a desktop session, because
  Freerouting's pass limit only works with its GUI enabled.
- For `finish2.py`: numpy in KiCad's Python.
- The shell scripts are zsh (the macOS default shell).

Environment variables (all optional; the shell scripts read them in `env.sh`, the Python
scripts in `paths.py`):

| Variable | Default | What |
|---|---|---|
| `KICAD_APP` | `/Applications/KiCad/KiCad.app` | KiCad install |
| `KICAD_CLI` | `$KICAD_APP/Contents/MacOS/kicad-cli` | |
| `KICAD_PYTHON` | KiCad's bundled `Python.app` (3.9) | Python with `pcbnew`; used by `cycle.sh` |
| `KICAD_SYMBOL_DIR` | KiCad's bundled symbol libraries | read by `gen_schematic.py` |
| `KICAD_DOCUMENTS_HOME` | `$TMPDIR/density-kicad-user` | kicad-cli can hang at start-up while it sets up `~/Documents/KiCad`; pointing it at an empty private folder avoids that. Set it yourself when you call kicad-cli directly. |
| `KICAD_MCP_SERVER_PYTHON` | `~/Applications/KiCAD-MCP-Server/python` | see above |
| `PCB` | `../pcb/density_proto.kicad_pcb` | board the scripts work on |
| `FAB_DIR` | `../fab` | where `gerbers.sh` and `gen5.py` write |
| `WORK` | `$TMPDIR/density-proto-work` | logs, DRC reports, intermediate boards |
| `JLCPCB_PARTS_DB` | `~/Library/Application Support/kicad-mcp/jlcpcb_parts.db` | optional local JLCPCB parts database for `gen5.py`'s cost estimate (skipped if missing) |

Run the Python scripts as `"$KICAD_PYTHON" gen3.py` (or with the full path to KiCad's Python);
`gen5.py`, `gen_schematic.py` and `mkstep.py` need no `pcbnew` and also run under any Python 3.

## The scripts, in the order they were used

| # | Script | What it does |
|---|---|---|
| 1 | `gen1.py [--fresh]` | Writes the project's own footprints (`DensityMidi.pretty`: fader, RP2350-Zero module, OLED header, SK6812MINI-RV LED, M3 hole) and library tables, creates the KiCad project, and creates the module and LED symbols in `DensityMidi.kicad_sym`. |
| 2 | `gen2.py` | Builds the first schematic from a parts list in code (every part with its value, footprint and nets, connected by net labels), and writes that parts list to `comps.json`. |
| 3 | `gen3.py --sync` | Imports the schematic into an empty board, then places every part (pots in a 4 x 4 grid with a switch and LED under each, the right-hand column, the top strip, chips in the channels between pot columns), draws the rounded 125 x 130 mm outline, and adds the inner ground planes. Without `--sync` it only re-places parts on the existing board. |
| 4 | `ledstub.py` | Gives each LED's ground pad a short track to its own via, before routing (so the router keeps clear) and again after (the router's import drops them). |
| 5 | `gen4.py <passes> <timeout>` | Autoroutes with Freerouting. With `STRIP_GND=1` the ground plane and most ground pins (all but those in `gnd_keep.json`) are hidden from the router, since the planes and vias join ground later. |
| 6 | `gen6.py` | Adds ground pours on the outer layers, sets thermal-relief rules, fills all zones, counts tracks and vias. |
| 7 | `drc.sh [out.json]` | Runs KiCad's design rule check and prints a summary by type, plus the nets with unconnected items. |
| 8 | `finish2.py repair <drc.json>` / `finish2.py all` | Finishes what the router left: deletes segments involved in shorts and clearance errors, then joins every split signal net and ties isolated ground islands to the plane with a small grid router. |
| - | `cycle.sh <tag> [passes]` | Steps 3-8 in one go (place, stubs, route, stubs, pours, then up to three DRC/finish passes), starting each time from an unplaced board saved after `gen3.py --sync`. This is how the layout was iterated. It edits the net-class clearance in the `.kicad_pro` (0.15 mm while routing, 0.14 mm for finishing). |
| 9 | `gen5.py` | Writes JLCPCB's BOM and placement (CPL) files from `comps.json` and the board's position file. LCSC part numbers are in the script. The placement file corrects rotation and origin per package to match JLCPCB's own footprints; those offsets were found by comparing pad positions with JLCPCB's footprints. Optionally prints a cost estimate. |
| 10 | `mkstep.py` | Writes simple block-and-cylinder STEP models for the parts with no library model (pot, encoder, fader, module, OLED, jack, LED) into `DensityMidi.3dshapes`. |
| 11 | `models.py <board>` | Attaches those models to the footprints on a board. Note: the checked-in board uses Alps' own model for the fader (`RS6011_P_alps.step`); running this replaces it with the block model. |
| 12 | `gen_schematic.py <in.kicad_sch> <netlist> <out.kicad_sch>` | Redraws the schematic as four wired, titled blocks on one A1 sheet, keeping every symbol's identity (UUID, value, footprint) so the board's links survive, with net names identical to the board's. Needs the schematic's netlist in KiCad's S-expression format: `kicad-cli sch export netlist --format kicadsexpr`. |
| 13 | `gerbers.sh [board] [zip name]` | Exports Gerbers and drill files with the layer set and options used for the order and zips them into `$FAB_DIR`. |

Helpers and data: `env.sh` and `paths.py` (locations and settings above), `kmcp.py`
(KiCAD-MCP-Server as a library), `comps.json` (parts list written by `gen2.py`, read by
`gen3.py` and `gen5.py`), `gnd_keep.json` (ground pins the router is still given with
`STRIP_GND=1`).

## Other outputs, made directly with kicad-cli

No script was kept for these; the commands are, with `KICAD_DOCUMENTS_HOME` set as above:

```sh
kicad-cli pcb export step --subst-models -o ../fab/density_proto_assembled.step ../pcb/density_proto.kicad_pcb
kicad-cli pcb render --side top -o ../pcb/density_proto_top.png ../pcb/density_proto.kicad_pcb
kicad-cli sch export pdf -o ../pcb/density_proto_schematic.pdf ../pcb/density_proto.kicad_sch
```

These are the standard commands, not necessarily the exact options used for the checked-in
files (render size, background and so on were not recorded).
