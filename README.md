# Density

A USB-MIDI controller with lots of knobs, each with a lit pad under it, designed to be
made and assembled by JLCPCB. KiCad hardware, firmware for the RP2350, and a browser
configurator that runs the real firmware core.

<!-- PHOTO: finished unit -->
![Density prototype, 3D render of the assembled board](hardware/density-proto/pcb/density_proto_3d.png)

- Documentation: <https://mo-seph.github.io/density/>
- Configurator and simulator (Chrome or Edge for USB upload): <https://mo-seph.github.io/density/configurator/>

## Boards

| Board | Size | Status |
|---|---|---|
| [Density prototype (`density-proto`)](hardware/density-proto/README.md) | 125 x 130 mm: 16 knobs with lit pads, 1 fader, 4 lit bank pads, encoder, 2 OLEDs, 2 pedal inputs | Made by JLCPCB and working. In daily use with Ableton Live. |
| Density Large B3 | 308 x 204 mm | In development, not manufactured. Only in the simulator; its files are on the `dev` branch. |

## What is where

| Folder | What |
|---|---|
| [`hardware/`](hardware/README.md) | One folder per board: KiCad project, fabrication files, printed parts, board definition |
| [`firmware/`](firmware/README.md) | PlatformIO firmware: portable core, board drivers, native unit tests, config upload tool |
| [`web/`](web/README.md) | The configurator: config editor, simulator (the core compiled to WebAssembly), USB uploader |
| [`docs/`](docs/index.md) | Source of the documentation site (MkDocs) |

## Quick start

1. Order the board from JLCPCB with the files in [`hardware/density-proto/fab/`](hardware/density-proto/fab/) (steps in the [board README](hardware/density-proto/README.md#ordering-from-jlcpcb)).
2. Solder on the RP2350-Zero module and two 0.96" SSD1306 OLED modules (set jumpers JP1-JP4 first; one OLED must be at address 0x3D).
3. Build and flash the firmware: `cd firmware && pio run -e density_proto -t upload` (hold BOOT on the module the first time).
4. Open the [configurator](https://mo-seph.github.io/density/configurator/), edit a config, and upload it on the Device tab.

The full walk-through is in [Getting started](docs/getting-started.md).

## Licence

Hardware: CERN-OHL-P-2.0. Firmware, web tool and scripts: MIT. Documentation: CC BY 4.0.
See [`LICENSE`](LICENSE) and [`LICENSES/`](LICENSES/).

## Branches

`main` holds only boards that are manufactured, production-ready, or deliberately chosen as
examples, each with working firmware and configurator support. Development happens on `dev`
(and feature branches off it), and a board is merged to `main` when it reaches that state.
