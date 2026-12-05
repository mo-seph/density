# Hardware

One folder per board. Each has its own README with status, cost, fabrication files and
ordering steps. All hardware is licensed CERN-OHL-P-2.0 (see [`../LICENSE`](../LICENSE)).

| Board | Picture | Status | Folder |
|---|---|---|---|
| Density prototype, 125 x 130 mm ("Density Controller Test v0.1") | <img src="../docs/assets/density_proto_front.jpg" width="240" alt="The finished prototype in its case"> | Manufactured and assembled by JLCPCB (2 boards, November 2026). Everything works; in daily use. | [`density-proto/`](density-proto/README.md) |

Density Large B3 (308 x 204 mm) is in development on the `dev` branch and has not been
manufactured. It appears here only once it has been made and tested.

## Folder convention

```
hardware/<board>/
  README.md   status, what is on it, cost, ordering steps, known issues
  pcb/        KiCad project, libraries, schematic PDF, renders
  fab/        exactly the files sent to the manufacturer (Gerbers, BOM, CPL), plus a STEP model
  print/      3D-printed parts (caps, case)
  board/      board definition for the configurator: layout.json, example configs
  tools/      scripts that generated or exported the board
```

How to add a board: [docs/new-board.md](../docs/new-board.md).
