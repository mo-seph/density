# Density prototype (density-proto), 125 x 130 mm

Silkscreen name: "Density Controller Test v0.1", dated 2026-11-17.

![The finished prototype in its printed case, from above](../../docs/assets/density_proto_front.jpg)

![The prototype seen at an angle](../../docs/assets/density_proto_angle.jpg)

The board itself, as a 3D render:

![3D render of the assembled board](pcb/density_proto_3d.png)

The printed case: the inside of the top shell, with its heat-set inserts, and the underside with its feet and screws.

![Inside of the top half of the printed case](images/case_top_inside.jpg)

![Underside of the case](images/case_underside.jpg)

Flat view of the top: [`pcb/density_proto_top.png`](pcb/density_proto_top.png), bottom:
[`pcb/density_proto_bottom.png`](pcb/density_proto_bottom.png).

## What is on it

- 16 rotary pots (Alps RK09K, 10k linear, 20 mm flat shaft) in a 4 x 4 grid at 25 mm pitch,
  each with a 6 x 6 mm tact switch and an addressable RGB LED (SK6812MINI-RV) below it: one
  "pad" per knob.
- One 60 mm fader (Alps RS6011SP, 10k linear).
- Four more pads in a column under the encoder (used as bank buttons by the example config).
- One push encoder (Alps EC11E, 30 detents, 20 mm flat shaft).
- Two headers for 0.96" SSD1306 I2C OLED modules (128 x 64), with solder jumpers to suit either
  power-pin order.
- Two 3.5 mm TRS jacks for expression pedals.
- A plug-in Waveshare RP2350-Zero module as the brain; USB-C on the module carries MIDI, a
  serial port for configuration, and power.
- 12-bit ADC (MCP3208) behind a 16:1 analogue multiplexer and op-amp buffers; three 74HC165
  shift registers for the switches and encoder; a 5 V level shifter for the LED data line.
- An 8-pin spare header (J5): 3V3, GND, GP0, GP1, GP26-GP29.
- 4 layers (one inner layer is a solid ground plane), all parts on the front, six M3 mounting
  holes with copper kept clear around them.

Pins, bit orders and timings for anyone writing firmware: [docs/electrical.md](../../docs/electrical.md).
Schematic: [`pcb/density_proto_schematic.pdf`](pcb/density_proto_schematic.pdf).

## Status

Two boards were ordered from JLCPCB on 2026-11-18, assembled by them, and work.

Checked on the real hardware (December 2026):

- all 20 LEDs;
- all 16 pads under the knobs and the 4 bank pads;
- the fader;
- the encoder, turn and push (it counted the wrong way at first; fixed in firmware, see below);
- both OLED displays;
- USB MIDI with Ableton Live, in daily use, together with the knobs.

Not reported as checked: the two pedal inputs, and the spare header J5 (nothing uses it).

## Known issues and next revision

None of these stops the board working.

| Item | What to do |
|---|---|
| OLED power pins | Modules differ in whether pin 1 is GND or VCC. JP1/JP2 (display 1) and JP3/JP4 (display 2) choose. Default is pin 1 = GND, pin 2 = 3V3. To change one, cut its factory bridge before bridging the other side, or 3V3 is shorted to GND. The jumpers are under the modules: set them before fitting the displays. |
| OLED addresses | Both displays share one I2C bus. Display 1 must answer at 0x3C and display 2 at 0x3D, so move the address-select resistor on the back of one module (modules often print the 8-bit forms, 0x78 and 0x7A). |
| Encoder direction | With A and B as wired, clockwise counted down. The firmware swaps them (`kEncoderReverse = true` in `firmware/src/board/density_proto/board_table.h`). Swap A and B on the next revision or keep the setting. |
| Decoupling distance | The decoupling capacitors of the ADC (U3) and the shift registers (U5-U7) are 7-11 mm from their supply pins. Fine at these speeds; move them closer next time. |
| Switch position | The switch body under each pot starts 6.95 mm from the shaft centre, so a knob wider than about 13 mm overhangs it. Moving the switch-and-LED groups further down was tried and needs the pot block re-routed; do it on the next revision. |
| Switch footprint | The tact switches use the generic 6 x 6 mm gull-wing footprint; the maker's own (longer) land pattern should be used next time. |
| USB bulk capacitance | 44 uF across USB 5 V (C3 + C4), more than the USB limit of 10 uF. If a hub resets on plug-in, remove C4. |
| LED current | 20 LEDs at full white draw 0.72-0.81 A from the module's unfused USB 5 V pin. There is no hardware limit; the firmware caps the estimate at 350 mA. Keep that cap in any firmware you write. |
| Pedal inputs | No clamp or protection. Expression pedals only; never connect CV or audio. |
| Thermal reliefs | 39 of the 67 two-pad passives have one pad flooded and one on a thin track. Add thermal reliefs next time. |
| 5 V feed | Narrows to 0.3 mm in two places on the back. Widen next time. |
| Slots | JLCPCB asks for slots at least twice as long as wide; the pot, encoder and fader slots are shorter and may draw a query. |
| Jack collar | The pedal jacks' 2 mm collar overhangs the top edge by about 1.6 mm. |
| Debug access | The RP2350-Zero's SWD pads are underneath it. Fit the module on sockets if you want a debugger. Its BOOT and RUN buttons are on top and need reaching through the case. |

## Design and review

- Layout was placed by script and routed with Freerouting plus clean-up scripts, not by hand:
  electrically complete, not tidy. Signals are 0.15 mm with 0.15 mm clearance; supply tracks
  0.3 mm, widened to 0.5 mm (3V3, AVDD) or 0.8 mm (5 V) where there is room. The scripts are in
  [`tools/`](tools/).
- KiCad's rule check: 0 unconnected items, 0 errors; the remaining warnings are cosmetic
  (silkscreen overlaps, and the 14 test points differ from their library footprint because
  their rings were removed). Schematic and board agree net for net.
- Two independent review passes (2026-11-17 and 2026-11-18) over the netlist, the layout and
  the manufacturing files found no blockers. Fixed as a result: pot, fader and encoder metal
  frames tied to GND; a separate ground via for the level shifter's enable pin; 5 V LED supply
  widened (drop at full white from 207 mV to 124 mV); tracks moved clear of mounting holes;
  leftover track tails, dead vias and 65 duplicate segments removed; the level shifter's
  rotation in the placement file corrected; ground vias added beside isolated ground pads;
  silkscreen widths and text heights raised to JLCPCB's minimums.
- A third pass added copper keepouts round all six mounting holes (3.5 mm from the hole centre
  on the outer layers, 2.6 mm on the inner ones), pulled copper 0.5 mm back from the board edge,
  stitched the front and back ground pours to the plane with vias on a 5 mm grid, and labelled
  the spare header's pins.
- Checked against the makers' documents: the RP2350-Zero pin order (Waveshare's pinout picture
  and dimension drawing; the drawing does not dimension the bottom row's distance from the
  edge, 1.38 mm is assumed, as for the side columns), the PJ-320D jack's pad order, the tact
  switch's internal pairing and lead span, the fader's holes (the lug hole is a 2.1 x 2.9 mm
  slot because Alps' drawing and Alps' 3D model disagree by 0.7 mm), and every BOM line pad by
  pad against JLCPCB's own footprint. Pots were moved 3.5 mm in the placement file because
  JLCPCB's origin for them is between the pins and the lugs, not at the shaft.
- No fiducials: JLCPCB does not need them at this size.
- Schematic as four separate images, easier to read on screen: [`pcb/schematic_blocks/`](pcb/schematic_blocks/).

## Cost

About EUR 180 landed in the Netherlands (November 2026) for 5 bare PCBs of which 2 were
assembled: roughly EUR 90 per working board. That excludes the RP2350-Zero module, the two
OLED modules, knobs and printed parts. Prices and stock change; check JLCPCB's quote.

## Fabrication files

| File | What |
|---|---|
| [`fab/gerbers_density_proto.zip`](fab/gerbers_density_proto.zip) | Gerbers and drill files (4 layers) |
| [`fab/bom_jlcpcb.csv`](fab/bom_jlcpcb.csv) | Bill of materials with LCSC part numbers, JLCPCB format |
| [`fab/cpl_jlcpcb.csv`](fab/cpl_jlcpcb.csv) | Placement file (positions and rotations matched to JLCPCB's own footprints) |
| [`fab/density_proto_assembled.step`](fab/density_proto_assembled.step) | 3D model of the assembled board, for case design |
| [`pcb/`](pcb/) | KiCad project (`density_proto.kicad_pro`), schematic PDF, renders |
| [`board/`](board/) | Board drawing for the configurator (`layout.json`) and example configs (`config.json`, `config.live.json`) |

## Ordering from JLCPCB

1. On JLCPCB's PCB order page, upload `fab/gerbers_density_proto.zip`.
2. Settings: 4 layers, 1.6 mm thick, 1 oz outer and 0.5 oz inner copper, JLCPCB's standard
   4-layer stack-up. In the Gerber viewer, check that the solid ground plane
   (`density_proto-In1_Cu.g1`) is taken as layer 2.
3. Turn on PCB Assembly: **Economic**, **top side**. Choose how many of the boards to assemble
   (the order above was 5 boards, 2 assembled).
4. Upload `fab/bom_jlcpcb.csv` as the BOM and `fab/cpl_jlcpcb.csv` as the placement (CPL) file.
   Check every line has a part in stock; the pot, fader, encoder and LED numbers are in the BOM
   (pot C202373, fader C370993, encoder C470754, LED C7279958).
5. Look at the placement preview before confirming, especially the level shifter U8 (SOT-23-5,
   near the bottom right of the pot block) and the pots, jacks and encoder.
6. JLCPCB may query the short slots for the pot, encoder and fader lugs; accept them as drawn.

## What you buy and solder yourself

JLCPCB does not fit these (they are not in the BOM):

| Ref | Part | Note |
|---|---|---|
| A1 | Waveshare RP2350-Zero | Solder on pin headers, or fit on sockets if you want to reach its SWD pads. USB-C at the top edge. |
| J1, J2 | Two 0.96" SSD1306 128 x 64 I2C OLED modules with a 4-pin header | Set JP1-JP4 first and re-address one module to 0x3D (see above). Pin 3 is SCL and pin 4 SDA on the board. |
| J5 | 1 x 8 pin header, 2.54 mm | Optional, spare I/O. |
| | Knobs for the pots' flat shafts, a fader cap, an encoder knob | Knob under about 13 mm diameter to clear the switch below. A fader cap longer than about 16 mm overhangs the bottom pad of the column at the top of travel. |
| | M3 screws or standoffs, printed caps and case | See [`print/`](print/README.md). |
| | USB-C cable | |

Solder jumpers JP1-JP4, test points and mounting holes have no parts.

## Bringing it up

1. Set JP1-JP4 for your OLED modules, re-address one module to 0x3D, then fit the module and
   the displays.
2. Flash the hardware-test firmware (`pio run -e density_proto_hwtest -t upload`, holding BOOT
   the first time) and go through its checks: shift-register chain, pads, knobs, LED colours
   and chain order, current cap, displays, encoder direction. See
   [`firmware/README.md`](../../firmware/README.md).
3. Flash the application (`pio run -e density_proto -t upload`) and upload a config from the
   configurator.

Full steps: [docs/getting-started.md](../../docs/getting-started.md).

## Links

- Firmware: [`firmware/`](../../firmware/README.md)
- Configurator: <https://mo-seph.github.io/density/configurator/> (source in [`web/`](../../web/README.md))
- Documentation: <https://mo-seph.github.io/density/>
- Electrical reference: [docs/electrical.md](../../docs/electrical.md)
