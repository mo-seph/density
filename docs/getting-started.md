# Getting started

This page takes you from nothing to a working Density prototype (the 125 x 130 mm board). It
assumes you can solder through-hole parts and use a command line.

## 1. Get boards made

Order the boards from JLCPCB with the files in
[`hardware/density-proto/fab/`](https://github.com/mo-seph/density/tree/main/hardware/density-proto/fab).
The [board README](https://github.com/mo-seph/density/blob/main/hardware/density-proto/README.md#ordering-from-jlcpcb)
lists the order settings (4 layers, Economic assembly, top side) and which file goes where.
JLCPCB fits every part except the microcontroller module, the displays and the spare header.

Buy separately:

- a Waveshare **RP2350-Zero** module and pin headers for it;
- two **0.96" SSD1306 128 x 64 I2C OLED modules** with 4-pin headers;
- knobs for the 16 pots, a cap for the fader, a knob for the encoder;
- M3 screws or standoffs, and a USB-C cable.

## 2. Print the parts

Pad caps with light pipes and a case. The files are not published yet; see
[3D printing](printing.md).

## 3. Fit the module and the displays

Do these in this order: the jumpers are under the display modules.

1. **Display power jumpers.** OLED modules come with either GND or VCC on pin 1. Look at yours.
   Each display position has two three-pad solder jumpers: JP1 and JP2 for display 1, JP3 and
   JP4 for display 2. As delivered, pin 1 = GND and pin 2 = 3V3. To swap them, cut the factory
   bridge on both jumpers of that display *before* bridging the other side; bridging first
   shorts 3V3 to GND.
2. **Display addresses.** Both displays share one I2C bus. The firmware expects display 1 at
   0x3C and display 2 at 0x3D. Most modules ship at 0x3C, so move the address-select resistor
   on the back of the module you will use as display 2 (modules often mark the positions with
   the 8-bit forms, 0x78 and 0x7A).
3. **Fit the displays** on their headers. By convention (and in the simulator) the left header,
   J1, holds display 1 (0x3C) and the right one, J2, display 2 (0x3D); the firmware itself
   tells them apart only by address. Pin 3 is SCL and pin 4 SDA.
4. **Fit the RP2350-Zero** (A1), USB-C towards the top edge. If you might want a debugger, put
   it on sockets: its SWD pads are on the underside.
5. Optionally fit the 8-pin spare header J5.

## 4. Flash the firmware

There is no prebuilt firmware download yet: you build it with
[PlatformIO](https://platformio.org/install/cli). The first build downloads the toolchain and
the RP2350 Arduino core, which takes a few minutes.

```sh
git clone https://github.com/mo-seph/density.git
cd density/firmware
pio run -e density_proto_hwtest      # hardware test firmware
pio run -e density_proto             # the application
```

**First flash.** Unplug the board, hold the **BOOT** button on the RP2350-Zero, plug in USB and
let go. A drive called `RP2350` appears. Then either run

```sh
pio run -e density_proto_hwtest -t upload
```

or copy `.pio/build/density_proto_hwtest/firmware.uf2` onto that drive. The board restarts.

**Hardware test.** The test firmware shows raw knob values, pad states and a shift-register
chain check on the displays, and has LED modes for checking colour and chain order (press the
encoder to change mode). Work through the list in
[`firmware/README.md`](https://github.com/mo-seph/density/blob/main/firmware/README.md#hardware-test-mode).
Display 2 must say `chain OK`.

**Application.** Then flash the real firmware. After the first time no button is needed:

```sh
pio run -e density_proto -t upload
```

On start-up a short rainbow runs along the pads:

![The start-up rainbow running across the pads, then the pads settling to their configured colours](assets/density_proto_boot.gif){ width="280" }

With no configuration loaded yet, the board
uses a built-in set-up (knobs CC 16-31, fader CC 32, pedals CC 33-34, pads 17-20 notes 36-39)
and display 1 says `No config.json: using defaults`. The very first start formats the board's
file area; the serial log says so once, which is expected.

The computer sees one USB device called `Density` with a MIDI port and a serial port.

## 5. Open the configurator

Open the [configurator](configurator.md) in Chrome or Edge (Web Serial is needed for uploading;
the editor and simulator work in any modern browser).

- **Editor** tab: a form and the raw JSON side by side. Every change is checked by the
  firmware's own loader, so the messages are the ones the board would show. "Reset to example"
  loads the example config for the prototype.
- **Simulator** tab: the board on screen, running the real firmware core. Try your config
  before uploading it.
- **Device** tab: connect to the board's serial port, upload, read back.

Every option is described in [Configuration](configuration.md).

## 6. Upload a config

On the **Device** tab, connect (choose the board's serial port when the browser asks), then upload. The page sends
the file, checks it on the board and restarts the board, which then loads it. Close any
serial monitor first: only one program can hold the port.

From the command line instead, with Python and pyserial (PlatformIO's own Python has it):

```sh
cd firmware
python tools/density_config.py put ../hardware/density-proto/board/config.json
python tools/density_config.py info     # board, build and file-system state
```

The example configs are in
[`hardware/density-proto/board/`](https://github.com/mo-seph/density/tree/main/hardware/density-proto/board):
`config.json` (four banks, general purpose) and `config.live.json` (for the Ableton Live
script, see [Ableton Live](live.md)).
