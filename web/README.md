# Density web: config editor, simulator and uploader

A static web page for the Density controller. It runs the firmware's own core (`../firmware/lib/core`), compiled to WebAssembly. Three tabs:

- **Editor**: a form for `config.json` beside its raw text; edit either. Every change is checked by the firmware's own config loader, so the messages are exactly the ones the board would show (with the line marked when the loader names one). Open, Save, Reset to example.
- **Simulator**: the selected board on screen, running the real firmware core: knobs, pads with their lights, faders, pedals, encoders and displays, plus a MIDI monitor, a panel to send MIDI to the device as a computer would, and (Web MIDI, Chrome or Edge) either mirroring to real MIDI ports or following a real board. "Power cycle" restarts the simulated device, start-up rainbow included.
- **Device**: connect to the board over USB serial (Web Serial, Chrome or Edge), read its info, upload the editor's config (with CRC check and reboot) and load the board's config into the editor.

**Board**: the selector in the header chooses the 125 x 130 prototype (the default) or Density Large B3 (308 x 204 mm; in development, not manufactured: it exists only as a KiCad design so far, and is here as an example of a second board). The choice is remembered in the browser; changing it reloads the page. The editor then checks configs against that board, "Reset to example" loads that board's example (`boards/proto.config.json`, a copy of `../hardware/density-proto/board/config.json`, or `boards/large_b3.config.json`), each board keeps its own draft, and the simulator draws that board. One WebAssembly build serves both: the page tells the core at start-up which board it is (`dm_set_board`).

On Large B3 every control is drawn where the KiCad board has it, with its config number beside it (K13 = `knob13`, F9 = `fader9`, 65 = `pad65`, E1-E5, Display 1-4; hover a control for its full name). Dashed pads have no light. The four displays are drawn in their real orientation (modules turned 90 degrees, header on the left, so the picture reads bottom to top); the Displays panel shows them upright. Only encoder 1 and displays 1-2 do anything today (the UI pages); the others are drawn and can be turned and pressed. The drawing fits the width of its column; the toolbar's Zoom (150-300 %) makes it bigger and scrollable when the controls are too small to grab.

There is no framework, bundler or CDN: plain ES modules, so the folder works from any static file server, offline.

## Run it

```sh
cd web            # from the repository root
python3 -m http.server 8000
```

then open <http://localhost:8000/>. Opening `index.html` as a file does not work (browsers do not load modules or WebAssembly from `file://`). Web Serial only works on `http://localhost` or `https://`, so GitHub Pages is fine for the Device tab too; the editor and simulator work in any modern browser.

## Following a real board

Simulator tab, Real MIDI ports, Web MIDI: **Follow a connected board**. Pick the board's own USB MIDI port (the page picks a port whose name contains `Density`, the USB name the firmware gives itself) and give the simulator the board's config (Apply config). Then:

- Every message the board sends appears in the MIDI panel as `⇐ board`, with what the simulator did with it (`move knob3`, `tap pad17`, or why it was not followed).
- A CC or note that a control or pad sends in the current bank moves that knob, fader or pedal to the value, or presses, releases or toggles that pad, so the simulated device runs into the same state and its displays and LEDs show what the board shows. A message that only one control in one other bank sends switches the simulator to that bank first (the board must be there).
- Which control a message belongs to is decided by the firmware core (`dm_follow` in `wasm/density_web.cpp`, using the simulated device's own config, bank and pad states); `js/follow.js` only carries out the answer.
- While following, nothing is sent to any MIDI port: the simulated device's own messages are listed (`simulated, not sent`) and dropped, so there is no feedback loop. Messages arriving on the port are not fed to the simulated device as computer MIDI.
- What it cannot see is listed on the page ("What following cannot see"): the encoder and the display pages (no MIDI), bank changes from bank pads without `send` or from the board's pages (until a control sends an address only one bank has), a non-shared control with the same address in every bank (applied in the simulator's bank), two bindings with the same address in a bank (skipped), pads and controls that send nothing, a control turned while waiting for pickup (it sends nothing), MIDI the computer sends to the board, and the phase of blink/pulse effects. Stored values match the board's to within one 7-bit step (MIDI carries 7 bits of the position).
- Needs Web MIDI (Chrome or Edge); elsewhere the mode is disabled and the rest of the page works. On Windows a MIDI port can be open in one program at a time, so close it in the DAW first. Tested in node against a second copy of the core standing in for the board (`test/follow.test.mjs`), **not yet against a real board**.

## Names from Live (SysEx)

The simulated device takes the Live script's names over SysEx exactly as the board does (`../firmware/LIVE_SYSEX.md`): the browser Hal reassembles the bytes with the board drivers' own `sysex.h` and hands whole messages to the core, which shows them on display 2.

- **Mirror to Web MIDI ports** passes SysEx both ways: Live's names in, the device's HELLO out. Web MIDI needs extra permission for SysEx, so turning mirroring on asks for it (`requestMIDIAccess({ sysex: true })`). If you refuse, mirroring still works for notes and CCs, the status line says that names are off, and the page does not ask again until it is reloaded (to change your mind: allow MIDI SysEx for the page in the browser's site settings, then reload). Following a board never asks for SysEx.
- **Names, as if from Live** (Simulator tab) sends one message to the simulated device without Live: choose what (row name, bank title, control name, value text, pad name, or clear all), the bank, the number (row 1-4; control as config.json counts analog controls: knob 1-16, then fader 17, pedals 18-19; pad 1-20) and, for a control or pad, its row; type the text (16 characters at most; empty removes the name) and press Send or Enter. The bytes are made by the firmware's own encoder (`dm_test_label`), not by JavaScript.
- The MIDI panel shows every SysEx in and out, decoded by the firmware's own code (`Label bank 1 group 2 = "Echo"`, `Hello (names up to 10 characters)`); someone else's SysEx shows as `not ours`.

To see it without Live: Apply config with `../hardware/density-proto/board/config.live.json`, then send a bank title and a row name or two for bank 1: display 2 switches from the bars to the names. Name knob 6 (control 6, row 2) and give it a value text, then turn knob 6: display 2 shows its name and value until 1.5 s after it stops.

## How it stays in step with the firmware

Nothing about the firmware's behaviour is written in JavaScript. `../firmware/lib/core` (loader, engine, LEDs, UI pages) is compiled to WebAssembly together with `wasm/density_web.cpp`, a `density::Hal` for the browser: inputs are set from JavaScript, time advances only when the page steps it, and LEDs, display framebuffers, MIDI, log and files are kept in memory for the page to read. The displays use Adafruit GFX's classic 5x7 font (`wasm/glcdfont.h`, copied from the library, BSD licence) and its text drawing rules, as the board does.

The built files are checked in (`wasm/density.js`, `wasm/density.wasm`, `wasm/build-info.json`), so the page works without Emscripten. **After changing anything in `../firmware/lib/core`, rebuild; after changing a board definition, sync; then run the tests.** From `web/`:

```sh
npm run build                    # ./build.sh: the WebAssembly, then ./sync-boards.sh
./sync-boards.sh                 # only the board copies (no Emscripten needed)
npm test                         # all four test files below
node test/smoke.mjs              # the built core behaves like firmware/test/test_app (knob 3 -> CC 18, pad 18 -> bank 2, error texts), Large B3 with its starter config, board copies current
node test/serial.test.mjs        # the upload protocol against a fake board and against firmware/tools/density_config.py
node test/follow.test.mjs        # following a board: a second core plays the board; the Web MIDI bridge's follow mode
node test/sysex.test.mjs         # names from Live: HELLO, the shared protocol examples, labels in pieces with clock bytes between, display 2, the bridge with SysEx granted and refused
```

`SHOW=1 node test/sysex.test.mjs` also prints display 2 as text.

### Board definitions: one source each

A manufactured board's definition lives with its hardware, in `../hardware/<board>/board/`: `layout.json` (the simulator's drawing), `config.json` (the starter config) and, for the prototype, `config.live.json` (for the Live script). Those are the files to edit. The page is plain static files and can only fetch what is inside `web/`, so `sync-boards.sh` copies the ones it fetches into `boards/`:

| Source | Copy the page fetches |
|---|---|
| `../hardware/density-proto/board/layout.json` | `boards/proto.json` |
| `../hardware/density-proto/board/config.json` | `boards/proto.config.json` |

`build.sh` runs it, and the smoke test runs `sync-boards.sh --check` and fails if any copy differs from its source. Do not edit the copies.

Density Large B3 is in development and not manufactured, so it has no hardware folder: `boards/large_b3.json` and `boards/large_b3.config.json` are its only copies and are edited in place. `boards/large_b3.json` and the core's `../firmware/lib/core/src/boards/density_large_b3.h` (and its numbering table `density_large_b3.md`) were generated from the Large B3 KiCad project, which is not yet published, so for now they are maintained as checked-in files and must be kept in step by hand. The smoke test fails if `boards/large_b3.json` does not match the core's counts and pad pairs.

The prototype's drawing was written by hand from its top render (`../hardware/density-proto/pcb/density_proto_top.png`). The page footer shows which core commit the WebAssembly was built from.

## Rebuilding the WebAssembly

Needs Emscripten and the ArduinoJson headers.

- Emscripten: install the emsdk **outside this project** (it is about 1 GB), e.g.
  ```sh
  git clone https://github.com/emscripten-core/emsdk.git ~/emsdk
  cd ~/emsdk && ./emsdk install latest && ./emsdk activate latest
  ```
  The emsdk needs Python 3.10 or newer; if `python3` is older (macOS's is 3.9), run those with `EMSDK_PYTHON=/opt/homebrew/bin/python3.12` or similar. `build.sh` finds `~/emsdk` (or `$EMSDK`) by itself; you do not need to change your shell profile.
- ArduinoJson: PlatformIO fetches it into `../firmware/.pio/libdeps/native/ArduinoJson` the first time the native tests run (`cd ../firmware && ~/.platformio/penv/bin/pio test -e native`). Or set `ARDUINOJSON_SRC` to a folder containing `ArduinoJson.h`.

## Files

| Path | What |
|---|---|
| `index.html`, `css/style.css` | The page |
| `js/main.js` | Start-up, shared config text, validation, tabs |
| `js/firmware.js` | JavaScript API over the WebAssembly (also used by the node tests) |
| `js/editor.js`, `js/jsonc.js` | Editor tab; JSON with comments, formatting |
| `js/simulator.js`, `js/midi.js` | Simulator tab (draws any board from its layout file); Web MIDI bridge (mirror, with SysEx when granted, or follow) |
| `js/follow.js` | Following a real board: carries out the core's answer for each message the board sends |
| `boards/proto.json`, `boards/large_b3.json` | Board drawings: every control's position in mm, keyed by its config number (`proto.json` is a copy, see above) |
| `boards/proto.config.json`, `boards/large_b3.config.json` | Example configs for "Reset to example" (`proto.config.json` is a copy, see above) |
| `js/serial.js` | The serial protocol (`console.cpp`), no DOM, tested in node |
| `js/device.js` | Device tab (Web Serial) |
| `wasm/density_web.cpp`, `wasm/glcdfont.h` | Browser Hal (board chosen at start-up from `../firmware/lib/core/src/boards/`) and C API |
| `wasm/density.js`, `wasm/density.wasm` | Built; checked in |
| `build.sh` | Builds the above, then runs `sync-boards.sh` |
| `sync-boards.sh` | Copies board definitions from `../hardware/*/board/` into `boards/`; `--check` compares only |
| `test/` | Node tests |

## Notes and limits

- The form edits a parsed copy of the JSON, so unknown keys (`_notes`, `calibration`, anything newer than the form) survive. Comments do not survive an edit made in the form (the text is rewritten); edits in the text keep them.
- LED colours on screen are lifted at the low end so the dim "floor" levels stay visible on a monitor; the board's total-current cap is not simulated.
- After an upload the page reconnects and reads the file back. Whether the board *loaded* it is only known if the board prints its `config loaded:` / `config.json:` line while the page is listening: the firmware's `@INFO` boot report ends before the config is read, so it cannot be asked for later. Because the same loader runs in the page and refuses invalid files, the result is the same.
