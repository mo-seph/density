# Density firmware

Firmware for the Density USB-MIDI controllers. `DESIGN.md` explains the architecture; this
file says how to build, flash and use it. Board facts (pins, chain order, bit order) are in
`../docs/electrical.md`. The board's example configs are in
`../hardware/density-proto/board/`; the browser configurator and simulator is in `../web/`.

Status: running on the two assembled prototype boards (December 2026): LEDs, pads, bank pads,
knobs, fader, encoder and both displays work. The pedal inputs have not been tried. On a new
board, flash the hardware test first and check each item, then the application (see "First
power-up" below).

## What you need

- PlatformIO Core. It is at `~/.platformio/penv/bin/pio` here (not on PATH). Below, `pio` means
  that path.
- For `tools/density_config.py`: Python with pyserial. PlatformIO's own Python has it:
  `~/.platformio/penv/bin/python`.

The first board build downloads the toolchain and the arduino-pico core (a few minutes).

## Environments

| Env | What |
|---|---|
| `native`, `native_engine`, `native_config`, `native_ui` | Core library unit tests on the Mac |
| `density_proto` | The 125 x 130 prototype: Waveshare RP2350-Zero |
| `density_proto_hwtest` | Same board, always in hardware test mode (`-DDENSITY_HW_TEST`) |

`default_envs` is still `native`, so a bare `pio test` keeps running the unit tests. Always
name the board env: `pio run -e density_proto`.

Board platform: the maxgerhardt fork of `platform-raspberrypi`
(the official PlatformIO platform has no RP2350 support), pinned to a commit, which brings
arduino-pico 6.1.0. Board id `waveshare_rp2350_zero`. 4 MB flash: 3 MB program, 1 MB LittleFS.
USB uses the core's default Pico SDK stack: one composite device with a USB serial port and a
class-compliant MIDI port, both named "Density" (USB product string and MIDI interface
string, `kUsbName` in `proto_hal.cpp`). The MIDI jack keeps arduino-pico's default name
`virtual-cable` and the manufacturer string is the core's default, so depending on the OS the
MIDI port may show as `Density` or with something added; not yet seen on hardware.

## Build

```sh
pio run -e density_proto            # firmware: .pio/build/density_proto/firmware.uf2
pio test -e native                  # core unit tests (on the Mac)
```

`density_proto` is the full firmware: it builds the portable application in `lib/core` and
`src/app.cpp` forwards to it. `density_proto_hwtest` leaves the core out (`lib_ignore = density-core`)
and runs only the hardware test.

## Flash

**First time (or if the board does not respond): BOOTSEL.**

1. Unplug the board. Hold the **BOOT** button on the RP2350-Zero module and plug in USB. Let go.
2. A drive called `RP2350` appears.
3. Either copy `.pio/build/density_proto/firmware.uf2` onto that drive, or run
   `pio run -e density_proto -t upload`. The board restarts by itself.

**After that:** `pio run -e density_proto -t upload` works without the button. PlatformIO
resets the board through the USB serial port (the 1200 baud trick). If that fails, use BOOTSEL,
or `~/.platformio/penv/bin/python tools/density_config.py bootsel`.

## First power-up

1. **Hardware test.** Hold BOOT, plug in, copy `.pio/build/density_proto_hwtest/firmware.uf2`
   to the `RP2350` drive (or `pio run -e density_proto_hwtest -t upload`). Work through
   "Hardware test mode" below: chain check, every pad, every knob, LED colours and chain order
   (modes 1 and 2), the current cap (mode 3), both displays, the encoder direction.
2. **Fix what it shows** in `src/board/density_proto/board_table.h` (only with a source in
   `../docs/electrical.md`), for example `kEncoderReverse`.
3. **Application.** `pio run -e density_proto -t upload` (or BOOTSEL and copy
   `.pio/build/density_proto/firmware.uf2`).

What the application does when it starts:

- The pads stay dark while the board waits up to 1.5 s for a serial terminal and mounts its
  files (the LED driver sends an all-dark frame first thing). The displays are blank until the
  application draws on them.
- Then the **start-up rainbow**: a short block of colour runs once along the pads, BTN1 to
  BTN20, in about 1.3 s, and the pads go to their normal lights. Controls and MIDI already work
  during it. `"boot_animation": false` in `config.json` turns it off. Worst frame by the
  driver's own estimate: 95 mA at `led_brightness` 1, 37 mA at the default 0.5 (cap 350 mA,
  USB budget 500 mA).
- **No `config.json` yet** (a fresh board): the built-in setup runs (CONFIG.md, "Built-in
  setup": knobs CC 16-31, fader CC 32, pedals CC 33-34, pads 17-20 notes 36-39, pads under
  the knobs show the knob level in blue) and display 0 opens on the About page with
  `No config.json: using defaults`. Load one as below.
- **The very first boot formats the file area.** A module that has never run this firmware has
  nothing LittleFS can mount where the files go, so the log says `LittleFS mount FAILED ...`
  then `LittleFS FORMATTED ... ALL FILES WERE LOST`. That is expected once. If it happens again
  after a config was loaded, something is wrong.
- A missing display does not stop anything: the other one works, and the log says which was
  found. The UI uses display 0 for its pages and display 1 for a second view, so with display 0
  missing the pages (and any config error message) are not visible.
- **Encoder direction** has not been checked on hardware. If the hardware test shows `last-`
  for a clockwise turn, set `kEncoderReverse = true`; until then the UI pages also step the
  wrong way.
- The computer sees one USB device named `Density` with a serial port and a MIDI port (see
  "Environments"). The web page's simulator can follow it: Simulator tab, Real MIDI ports,
  "Follow a connected board" (`../web/README.md`).

## Watch the log

```sh
pio device monitor -e density_proto
```

The board waits up to 1.5 s at power-up for a terminal so the start-up report is seen. Start-up
report: LittleFS state and whether `/config.json` exists, the ADC clock and chip-select high
time, the raw shift-register word with the chain check (spare bit 1, 25th bit 0), LED driver
state, and which displays answered.

Starting USB MIDI re-enumerates the USB device, which closes a terminal that was already open,
so the live boot report is easy to miss. The board keeps it: `density_config.py info` (or
typing `@INFO` in a terminal) prints it again as `BOOT ...` lines, together with the filesystem
state and the MIDI drop counters.

**Filesystem.** The firmware never formats silently. If LittleFS will not mount, the log says
so, the board formats it once and logs `LittleFS FORMATTED ... ALL FILES WERE LOST`; `info`
then shows `FS formatted at boot (...)` until the next restart. The app just finds no
`/config.json` or calibration (reading them fails).

**Saving pauses inputs and MIDI.** arduino-pico's LittleFS turns interrupts off and stops
core 1 for every flash erase and program. So while the firmware saves a file (pedal
calibration, or a config uploaded with `density_config.py put`) the buttons, encoder, USB MIDI
and serial, and the displays all pause, for some tens of milliseconds per file. A press or an
encoder click made entirely inside that pause is missed; MIDI messages are held, not lost.
Afterwards the input sampler ignores the timer's burst of catch-up ticks and starts debouncing
and decoding afresh (counted as `input resyncs` in the hardware test's status line).

## Load a configuration

The configuration is `/config.json` in the board's flash (LittleFS). The firmware reads it at
start-up. Two ways to put it there:

**1. Over USB serial (normal way; keeps calibration and other files):**

```sh
~/.platformio/penv/bin/python tools/density_config.py put ../hardware/density-proto/board/config.json
```

Any config file works the same way, for example `../hardware/density-proto/board/config.live.json`
(for the Live script, `LIVE.md`) or one saved from the web configurator.

This checks that the JSON parses, uploads it, checks the CRC on the board, writes it safely
(temp file then rename), checks that the length the board reports writing matches what was
sent, and restarts the board so it loads the new file. Empty files are refused (by the tool
and by the board). Close any serial
monitor first: only one program can hold the port. Other commands:

```sh
... density_config.py get                 # print the config on the board
... density_config.py get -o backup.json
... density_config.py ls                  # list files
... density_config.py rm /some/file
... density_config.py info                # board, build, filesystem state, MIDI drops, boot report
... density_config.py reboot | bootsel
```

**2. Whole filesystem image (`uploadfs`):**

PlatformIO builds the image from a `data/` folder next to `platformio.ini`. This repository has
none (the configs live with the board, in `../hardware/density-proto/board/`, and method 1 is
the one used), and `data/` is git-ignored. To use it anyway:

```sh
mkdir -p data && cp ../hardware/density-proto/board/config.json data/config.json
pio run -e density_proto -t uploadfs
```

This replaces the **entire** filesystem with the contents of `data/`, so pedal calibration or
anything else the firmware saved is lost.

Why not a USB drive? arduino-pico has two drive features. `SingleFileDrive` shows one LittleFS
file to the computer, but the computer can only read or delete it, not write it. `FatFSUSB`
shows a writeable drive, but only for a FAT filesystem. While the computer has a FAT drive
mounted, the firmware must not touch it, and a desktop keeps the drive mounted the whole time
the board is plugged in. So the firmware could not save calibration while connected. Both
features work alongside MIDI on the Pico SDK USB stack. Neither lets the user write the file
while the firmware keeps a filesystem it can write. Sources:
https://arduino-pico.readthedocs.io/en/latest/singlefile.html and
https://arduino-pico.readthedocs.io/en/latest/fatfsusb.html.

Settings changed on the controller's own Settings page (pickup on/off, pickup light) are kept
in `/settings.json` and override the same keys in `config.json`, also after a new upload
(CONFIG.md, "Settings on the device"). To go back to `config.json`'s values, use Reset to
config on that page, or `density_config.py rm /settings.json` and restart the board.

The serial protocol is documented at the top of `src/board/density_proto/console.cpp`. Every
command and reply line starts with `@`, so log lines can be mixed in.

## Hardware test mode

`density_proto_hwtest` always runs this instead of the application (`density_proto` runs
the application; the weak stubs in `src/app_stub.cpp` would run it only if `src/app.cpp` were
left out). Flash it first on a new board.

**LEDs**
- Knob *i* sets the brightness of pad *i*'s LED. Each pad has its own hue around the colour
  wheel. Pad 1 (BTN1) is red, then the colour changes a bit per pad. If the colours are in the
  wrong places, the LED chain map is wrong.
- Pads 17, 18 and 19 (BTN17-19) follow the fader, pedal 1 and pedal 2. Pad 20 stays dim.
- A pressed pad lights solid white.
- The encoder moves a blinking white highlight across the pads, in pad order.
- The encoder **switch** cycles the LED mode:
  - **0, normal**: as above.
  - **1, pad walk**: one pad lit at a time, in pad order BTN1, BTN2, ..., every 0.4 s. Display 0
    says in large text which pad should be lit (`BTN 7`) and its chain position. This is the
    clearest test of the chain map.
  - **2, colour order**: every LED pure red, then pure green, then pure blue, a second each,
    repeating. Display 0 says in large text which colour you should see (`RED`, `GREEN`,
    `BLUE`) and the log says it too. If what you see differs, the LEDs are not GRB (see below).
    The level is low enough that the current cap never scales it.
  - **3, current-cap test**: all 20 at full white. The driver must scale this down to the cap
    (350 mA estimated). Display 0 shows the estimate before and after the cap, for example
    `LED 740>348mA`.

**Display 0 (address 0x3C)** (modes 0 and 3; modes 1 and 2 show the large text above)
- Top bar: encoder position, the direction of the last step (`last+` or `last-`), the
  reminder `CW=+` (clockwise should count up), and `S` while the switch is held.
- Four rows of four: raw values (0-4095) of knobs RV1-RV16, laid out like the knobs.
  Expect about 40-4055 end to end (the buffer cannot reach the rails).
- `F`, `P1`, `P2`: fader and pedals. An empty pedal socket reads about 0.
- Main loop rate in Hz, duration of the last `poll()` in µs, and the LED mode.
- LED current estimate before and after the cap, and the measured shift-register sample rate
  (`SR`, expect 4000).

**Display 1 (address 0x3D)**
- Top bar: `chain OK` or `chain FAULT`, and `D0ok` when display 0 was found. The chain check
  clocks one bit more than the 24 data bits: the last shift register's serial input is tied
  to GND, so that 25th bit must read 0, and the unused input U7 D7 must read 1. Both must hold
  for `chain OK`.
- Pad grid in board layout: a 4 x 4 block (BTN1-16, left to right, top to bottom) and the
  column of four (BTN17-20). A filled box means pressed.
- Raw shift-register word in hex. Nothing pressed should read `FFFFFF`, except the encoder
  A/B bits.
- `sp1 x0`: the spare bit and the 25th bit (right is 1 and 0; a `!` follows if not).
- Live encoder A, B and switch levels.
- `MIDI ok` when the computer has opened the MIDI device.
- `drop N`: MIDI messages lost so far (see "MIDI out" below).
- Bottom line: the last MIDI message received.

Either display can be missing. The other still works, and the log says which was found.

**MIDI out, channel 1**
- Pad press/release: note 36 + pad, velocity 127. Release sends note off.
- Knob, fader or pedal moving more than 48 raw counts: CC 20 + control. Knobs are CC 20-35,
  the fader CC 36, the pedals CC 37-38. The value is raw / 32.
- Encoder detent: CC 50, value 65 clockwise and 63 anticlockwise (relative).

**Sending.** Messages go straight to the USB TX FIFO (16 packets) when nothing is waiting,
otherwise into a 128-message queue that every `poll()` drains. If that queue fills, a new CC
replaces the oldest queued CC for the same channel and number (it is out of date anyway;
counted as superseded, not dropped). A note off never loses out to a CC: if needed the oldest
CC is dropped to make room. Otherwise the new message is dropped and counted. Messages sent
while no computer has the MIDI device open are dropped and counted too. The count is `drop N`
on display 1, in the status line, and in `density_config.py info`.

**MIDI in**: every note or CC is logged and shown on display 1. Other messages (clock, sysex,
...) are skipped; each `midiReceive()` call looks at no more than 32 USB packets. (In the hardware
test SysEx is reassembled as in the application but nobody takes it: once eight are waiting,
new ones are dropped and counted.)

**Serial log**: one line per pad press/release, analog change, encoder step, switch and MIDI
message in. Every 5 s it logs a status line with the loop rate, `poll()` time (last and
worst), scan time, shift-register rate, LED current, MIDI state, dropped and superseded
messages, display frames pushed and input resyncs.

### What to check first, and what might need changing

- **Shift-register chain.** Display 1 must say `chain OK`.
- **Encoder direction.** If turning clockwise shows a negative count in the hardware test,
  set `kEncoderReverse = true` (in `src/board/density_proto/board_table.h`). Display 0's top
  bar shows `last-` and the log says `counts down` when that happens; `CW = +` is the
  expectation.
- **Encoder steps per click.** The decoder expects detents at A/B = 00 and 11 (two edges per
  click). If one click gives 0 or 2 steps, look at the live A/B levels on display 1.
- **LED colours.** Use LED mode 2. If the colours do not match the words on display 0 (for
  example red and green swapped), the LEDs are not GRB. The byte order is set in
  `LedChain::startFrame()`.
- **LED timing.** 0 bit high 375 ns, 1 bit high 625 ns, period 1.25 µs
  (`src/board/density_proto/sk6812.pio`).
- **Display orientation.** If the picture is upside down, set a rotation for the display.
- The shift-register CLK INH pin is assumed to be tied low.

## SysEx (names from Live)

The application takes names from the Live script over SysEx and says HELLO at start-up
(`LIVE_SYSEX.md`; what the screens show is in `LIVE.md`). In the driver (`proto_hal.cpp`):

- **In.** `midiReceive()` is still the one place USB MIDI is read. SysEx packets (CIN 4-7) and
  system packets are unpacked to bytes for the reassembler (`lib/core/src/sysex.h`); a whole
  message, F0 to F7, goes into a ring of 8 for `midiReceiveSysEx()`. Real-time bytes (clock)
  between or inside SysEx packets are ignored; a message over 64 bytes (`kMaxSysEx`) or cut
  short by another status byte is dropped and counted. When the ring is full `midiReceive()`
  stops for that call and returns false, so nothing is lost: the application empties the ring
  in the same loop pass, and USB holds the rest (the 64-byte USB receive buffer fills, the host
  waits). Channel messages are never dropped or reordered by any of this; at worst one waits one
  loop pass (about 1 ms).
- **Out.** `midiSendSysEx()` takes a message only when nothing else is queued and the previous
  SysEx has gone (otherwise false; the application retries): it is cut into USB-MIDI packets
  and written ahead of anything sent after it, never with a channel message in its middle. The
  only SysEx the firmware sends is HELLO (8 bytes, 3 packets), at most five times after start-up.
- **Counters**: `@INFO` (and `density_config.py info`) prints `@SYSEX in=... dropped=... out=...`.
- **Worst case.** The script sends at most 24 messages per 50 ms (about 480 a second, each at
  most 27 bytes = 9 packets: about 13 kB/s, a few per cent of what USB full speed carries).
  Per loop pass the driver reads at least 32 packets (more when channel messages are mixed in),
  so at about 1 kHz it can take some 4000 label messages a second: about ten times the most the
  script sends. Decoding and storing one costs a few microseconds. A burst while knobs move
  does not delay outgoing CCs (SysEx is only received) and delays incoming CCs from Live by at
  most one loop pass.

## Timing (estimated, not measured)

| Work | Where | Cost |
|---|---|---|
| Analog scan: 16 knobs (address change, one thrown-away conversion, one kept), fader, 2 pedals | `poll()`, core 0 | 34 MCP3208 frames at 1 MHz: 24 µs of clocks, then CS held high at least 500 ns (datasheet tCSH), plus call overhead, about 25-26 µs each: **about 0.86-0.9 ms** |
| Shift registers (24 bits bit-banged), debounce, quadrature | timer IRQ, core 0, 4 kHz | about 6-8 µs per sample, about 3 % of core 0. Stops while a file is written (see "Saving pauses inputs and MIDI"). |
| MIDI out queue | `poll()`, core 0 | a few µs when messages are waiting |
| LEDs | PIO + DMA | a few µs of CPU per `showLeds()`. A new frame starts at most every 700 µs. A newer frame waiting in between is sent next. |
| Display push | core 1 | `flushDisplay()` copies 1 KB, about 1 µs. Core 1 pushes it over I2C in about 25 ms. |
| USB | USB IRQ every 1 ms | small |

So `poll()` costs about 0.9 ms and the loop runs at roughly 1 kHz. The engine and LED work
come on top. The hardware test shows the real figures. The knob scan is the limit: the
MCP3208 clock may not go above 1 MHz at 3.3 V, chip select must stay high at least 500 ns
between frames (the wait is computed from the system clock at start-up and logged), and each
knob needs a settling conversion after its mux address changes. The constants `kKnobSamples` and `kDirectSamples` in `proto_hal.h`
set the averaging. Each extra knob sample adds about 0.4 ms. Each extra direct sample adds
about 80 µs.

At 400 kHz the I2C bus moves about 40 full frames per second in total. Two displays at
20 Hz each fill it. The newest frame always wins: if a display is flushed again before core 1
has sent the last frame, the older one is dropped.

## Source layout (board side)

```
src/main.cpp                      Hal instance, setup/loop, core 1 entry points
src/app.h, src/app_stub.cpp       integration hook (weak stubs run the hardware test)
src/hw_test/                      hardware test mode
src/board/board.h                 board selection (BoardHal = ProtoHal)
src/board/density_proto/
  board_table.h                   counts, pins, bit map, LED chain map, padUnder
  proto_hal.*                     density::Hal: analog scan, MIDI, files, log
  inputs.*, input_logic.h         shift-register sampler, debounce, quadrature decoder,
                                  catch-up rule after a pause (SampleGate)
  midi_queue.h                    outgoing MIDI queue and its drop policy
                                  (SysEx in and out: proto_hal.cpp with lib/core/src/sysex.h)
  leds.*, sk6812.pio(.h)          SK6812 PIO + DMA driver, gamma, current cap
  oled.*                          density::Display over GFXcanvas1 + Adafruit_SSD1306 on core 1
  console.cpp                     serial file-transfer commands
tools/density_config.py           host side of the serial file transfer
```
