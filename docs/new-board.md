# Making a new board

A new Density board has two halves: the hardware (a KiCad project that JLCPCB can make and
assemble) and the software (a description the firmware core and the simulator share, plus a
driver for the real pins). This page lists what each half needs, in the order it is usually
done.

## Branch policy

`main` holds only boards that are manufactured, production-ready, or deliberately chosen as
examples, each with working firmware and configurator support. Development happens on `dev`
(and feature branches off it), and a board is merged to `main` when it reaches that state.

So start a new board on a branch off `dev`.

## Hardware

### Folder

Each board lives in `hardware/<board>/`, named in lower case with hyphens (for example
`density-proto`):

| Folder | Must contain |
|---|---|
| `README.md` | What is on the board, status (made / works / tested, and exactly what was tested), approximate cost, links to every fabrication file, how to order, what to buy and solder yourself, known issues and next-revision items. Use [`hardware/density-proto/README.md`](https://github.com/mo-seph/density/blob/main/hardware/density-proto/README.md) as the pattern. |
| `pcb/` | The KiCad project (`.kicad_pro`, `.kicad_sch`, `.kicad_pcb`), project libraries (symbols, footprints, 3D models, with `sym-lib-table` and `fp-lib-table` pointing inside the folder), a schematic PDF and renders of the top, bottom and 3D view. |
| `fab/` | Exactly what is sent to the manufacturer: the Gerber and drill zip, `bom_jlcpcb.csv`, `cpl_jlcpcb.csv`, and a STEP model of the assembled board for case design. |
| `print/` | Printed parts (sources and STL/3MF), with a README. |
| `board/` | The board definition for the configurator: `layout.json` (the simulator's drawing) and at least one example `config.json`. |
| `tools/` | Scripts that generated or exported the board, with a README saying what each does. |

### Design for JLCPCB assembly

- All parts on the front, chosen from parts JLCPCB stocks for **Economic** assembly. Check real
  stock on each part's page, not only the search results.
- Calculate placement rotations and offsets against JLCPCB's own footprints, and check the
  placement preview after uploading; check every line of the BOM pad by pad.
- Plan the modules and parts you will fit yourself (microcontroller module, displays) so they
  plug into headers.

### Review before ordering

A clean DRC is not enough. Before any order the board gets at least one real review pass over
the netlist and the layout, with the fixes made and the findings that were left recorded in the
board's README, and with stubs, dangling tracks and leftover vias removed. Print the board 1:1
and offer the real parts up to it. The prototype's README shows the kind of findings to expect.

For automated design checks (I2C and SPI buses, addressable LED chains, regulators, part
models), use [boardlint](https://github.com/mattvenn/boardlint) on the KiCad project.

## Software

Read [`firmware/DESIGN.md`](https://github.com/mo-seph/density/blob/main/firmware/DESIGN.md)
first. The rule that shapes everything: the portable core in `firmware/lib/core` never touches
a pin; it sees a board only through `density::Hal`
([`hal.h`](https://github.com/mo-seph/density/blob/main/firmware/lib/core/include/density/hal.h)).
What a board *has* is fixed at compile time; what its controls *do* comes from `config.json`.

The core sees:

- **Analog controls**: one flat list, AnalogId 0..N-1, knobs first, then faders, then pedals.
  The driver returns raw 12-bit readings.
- **Pads**: a button and the LED beside it are one pad. PadId i is button i and LED i; the
  driver hides the LED chain order. Pads 0..numLitPads-1 have a light, the rest are plain
  buttons.
- **Encoders** (detent steps, push), **displays** (128 x 64 monochrome framebuffers), MIDI,
  SysEx, small files, a log.
- Limits (`firmware/lib/core/include/density/types.h`): 48 analog controls, 128 pads, 8 banks,
  6 encoders, 6 displays. A larger board means raising these and checking memory.

### 1. Board description (core)

Add `firmware/lib/core/src/boards/<board>.h`, modelled on
[`density_proto.h`](https://github.com/mo-seph/density/blob/main/firmware/lib/core/src/boards/density_proto.h):
a `padUnder` array (for each analog control, the pad physically paired with it, or `kNone`) and
a `BoardDesc` (`board_desc.h`) with the id (for example `"density_mine"`), a title, and the
counts of knobs, faders, pedals, pads, lit pads, encoders and displays. No pins go here. For a
board generated from KiCad, generate this header (as `density_large_b3.h` is) rather than
writing it by hand, and also write a numbering table so config numbers (`knob1`, `pad1`) map to
physical controls.

Register it in [`boards.h`](https://github.com/mo-seph/density/blob/main/firmware/lib/core/src/boards/boards.h):
include the header, add it to `kAll`, and add a `static_assert(k<Board>.fitsCore(), ...)`.

### 2. Driver (real hardware)

Add `firmware/src/board/<board>/`, following
[`src/board/density_proto/`](https://github.com/mo-seph/density/tree/main/firmware/src/board/density_proto):

- `board_table.h`: pins, bus speeds, ADC channel and mux map, shift-register bit map, LED chain
  map (`kChainToPad`), encoder settings, each fact with its source. Take counts from the board
  description, so they live in one place, and `static_assert` that the tables match them.
- A class implementing `density::Hal` (the prototype's is `ProtoHal` in `proto_hal.*`): `begin()`
  brings up USB (name and MIDI), the filesystem, inputs, LEDs and displays; `poll()` scans the
  analogue inputs and latches buttons and encoders, once per loop pass; plus LEDs (gamma and a
  total-current cap in the driver), displays, MIDI and SysEx, files and log. Reuse the
  prototype's pieces where the hardware is the same (`input_logic.h`, `midi_queue.h`, the
  SK6812 PIO driver, the OLED core-1 pusher, `console.cpp` for the serial file protocol that the
  configurator and `density_config.py` speak).
- Select it in `firmware/src/board/board.h` (`using BoardHal = ...`). Today that file names the
  prototype only; with a second real board, choose by a build flag set in the board's
  environment.
- Add `[env:<board>]` (and a hardware-test environment) to `firmware/platformio.ini`.
- Give the board a hardware-test mode like `src/hw_test/`: raw values on the displays, a chain
  check, LED walk and colour-order modes, so a new board can be checked item by item before the
  application runs.

### 3. Simulator and configurator

- Put the drawing in `hardware/<board>/board/layout.json`, in the same format as
  [`hardware/density-proto/board/layout.json`](https://github.com/mo-seph/density/blob/main/hardware/density-proto/board/layout.json)
  (every control's position in mm, keyed by its config number), and an example `config.json`
  beside it.
- Add both to the list in `web/sync-boards.sh`, which copies board definitions into
  `web/boards/` (the page fetches from there), and run it.
- Add the board to `BOARDS` in [`web/js/main.js`](https://github.com/mo-seph/density/blob/main/web/js/main.js)
  with its `layout` and `example` paths, and to the board selector in `web/index.html`.
- The browser Hal (`web/wasm/density_web.cpp`) needs no change: it looks the board up by id in
  `boards::kAll` (`dm_set_board`). Rebuild the WebAssembly with `web/build.sh` (needs Emscripten
  and ArduinoJson; see [`web/README.md`](https://github.com/mo-seph/density/blob/main/web/README.md))
  and check in `web/wasm/density.js` and `density.wasm`.

### 4. Tests

- Native tests (`cd firmware && pio test -e native`): extend
  [`test/test_boards/test_boards.cpp`](https://github.com/mo-seph/density/blob/main/firmware/test/test_boards/test_boards.cpp)
  with the new description's counts and `padUnder` spot checks, and an end-to-end run of the
  board's example config on `FakeHal` (`test/support/fake_hal.h`).
- Web tests (`cd web && npm test`): `smoke.mjs` boots each board's example in the WebAssembly
  core and checks that `web/boards/` matches `hardware/*/board/`; add the new board's checks
  there.
- On hardware: the hardware-test firmware first, every item, then the application.

### 5. Documentation and merge

Write the board's README (status precisely: what was tested and what was not), add the board to
[`hardware/README.md`](https://github.com/mo-seph/density/blob/main/hardware/README.md) and to
this site, and add an electrical reference page like [the prototype's](electrical.md). Merge to
`main` when the board has been made, works, and has firmware and configurator support.
