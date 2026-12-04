# Electrical reference: the prototype

This page describes the 125 x 130 mm prototype ("Density Controller Test v0.1") electrically,
in enough detail to write firmware for it from scratch. It is written so that another engineer,
or an AI coding assistant, can work from this page alone.

Each table names its source. Paths are in the repository:

- **PCB**: `hardware/density-proto/pcb/density_proto.kicad_pcb` (pad-to-net assignments; the
  schematic `density_proto.kicad_sch` has the same nets) and the module symbol in
  `hardware/density-proto/pcb/DensityMidi.kicad_sym`.
- **Firmware**: `firmware/src/board/density_proto/` (`board_table.h`, `proto_hal.cpp`,
  `proto_hal.h`, `inputs.cpp`, `inputs.h`, `input_logic.h`, `leds.cpp`, `leds.h`,
  `sk6812.pio`, `oled.cpp`) and `firmware/lib/core/src/boards/density_proto.h`.

Where a fact comes only from the design notes kept during the board's review, it says so.
Things that could not be confirmed from these files are listed at the end under
[Not verified](#not-verified).

## Block diagram

```
USB-C ── RP2350-Zero (A1) ──┬─ SPI0 (GP2-GP5) ──── MCP3208 ADC (U3) ── CH0 ◄─ buffer ◄─ CD74HC4067 mux (U1) ◄─ 16 pots
         5V, 3V3 out        │                                        ├ CH1 ◄─ buffer ◄─ fader
                            │                                        └ CH2, CH3 ◄─ pedal jacks
                            ├─ GP6-GP9 ──────────── mux address S0-S3
                            ├─ GP10-GP12 ────────── 3 x 74HC165 (U5, U6, U7) ◄─ 20 switches, encoder A/B/switch
                            ├─ GP13 ── 74AHCT1G125 (U8, 5 V) ── 33 R ── 20 x SK6812MINI-RV
                            ├─ GP14/GP15 (I2C1) ─── two SSD1306 OLED modules (J1, J2)
                            └─ GP0, GP1, GP26-GP29 ─ spare header J5
```

![Top view of the board with reference designators](assets/density_proto_top.png)

*Top view (KiCad render). Pots RV1-RV16 run left to right, top to bottom; the fader RV17 is on the right, the encoder ENC1 top right, the module A1 top centre between the pedal jacks J3 and J4, the display headers J1 (left) and J2 (right).*

## Microcontroller module

Waveshare RP2350-Zero (RP2350A, 4 MB flash), plugged into footprint A1, USB-C at the top edge.
The firmware is built with arduino-pico 6.1.0 via PlatformIO (board id `waveshare_rp2350_zero`;
`firmware/platformio.ini`).

### GPIO assignment

| GPIO | Net | Function | Direction / mode in firmware |
|---|---|---|---|
| GP0 | GP0 | Spare, header J5 pin 3 | unused |
| GP1 | GP1 | Spare, header J5 pin 4 | unused |
| GP2 | ADC_SCK | MCP3208 CLK (U3 pin 13) | SPI0 SCK |
| GP3 | ADC_MOSI | MCP3208 DIN (U3 pin 11) | SPI0 TX |
| GP4 | ADC_MISO | MCP3208 DOUT (U3 pin 12) | SPI0 RX |
| GP5 | ADC_CS | MCP3208 /CS (U3 pin 10) | plain GPIO output (not SPI CSn) |
| GP6 | MUX_S0 | CD74HC4067 S0 (U1 pin 10) | GPIO output |
| GP7 | MUX_S1 | CD74HC4067 S1 (U1 pin 11) | GPIO output |
| GP8 | MUX_S2 | CD74HC4067 S2 (U1 pin 14) | GPIO output |
| GP9 | MUX_S3 | CD74HC4067 S3 (U1 pin 13) | GPIO output |
| GP10 | SR_CLK | 74HC165 CP, all three (pin 2) | GPIO output, bit-banged |
| GP11 | SR_LOAD | 74HC165 /PL, all three (pin 1) | GPIO output, idle high |
| GP12 | SR_DATA | 74HC165 Q7 of U5 (pin 9) | GPIO input, internal pull-up on |
| GP13 | LED_DATA | 74AHCT1G125 input (U8 pin 2) | PIO state machine, side-set |
| GP14 | SDA | OLED J1/J2 pin 4 | I2C1 SDA (`Wire1`) |
| GP15 | SCL | OLED J1/J2 pin 3 | I2C1 SCL (`Wire1`) |
| GP26 | GP26 | Spare, J5 pin 5 | unused |
| GP27 | GP27 | Spare, J5 pin 6 | unused |
| GP28 | GP28 | Spare, J5 pin 7 | unused |
| GP29 | GP29 | Spare, J5 pin 8 | unused |

Sources: PCB (A1 pads 1-23 and the symbol's pin names: pad 1 5V, 2 GND, 3 3V3, 4-7 GP29-GP26,
8 GP15, 9 GP14, 10-13 GP13-GP10, 14-21 GP9-GP2, 22 GP1, 23 GP0) and `board_table.h`
(`kPinAdcSck` = 2 ... `kPinScl` = 15). They agree.

Header J5 (PCB): pin 1 3V3, 2 GND, 3 GP0, 4 GP1, 5 GP26, 6 GP27, 7 GP28, 8 GP29. Silkscreen
labels: 3V, G, 0, 1, 26, 27, 28, 29.

GP2/GP3/GP4 are SPI0's SCK/TX/RX functions; GP10 and GP12 happen to be SPI1 SCK and RX, so a
hardware SPI could clock the shift registers, but GP11 must then stay a plain GPIO. The
firmware bit-bangs them.

## Power

| Rail | Source | Loads | Decoupling (PCB) |
|---|---|---|---|
| +5V | Module pad 1: USB VBUS, no fuse | LED chain (20 x SK6812MINI-RV), level shifter U8 | C3, C4 22 uF; C35-C55 100 nF (one beside each LED and U8) |
| +3V3 | Module pad 3: the module's regulator output | Shift registers U5-U7, switch pull-ups, I2C pull-ups, OLED modules (via JP1-JP4), J5 | C2 10 uF; C32-C34 100 nF at U5-U7 |
| AVDD | +3V3 through ferrite bead FB1 (600 R at 100 MHz) | Pots and fader (track ends), mux U1, op-amp U4, ADC U3 (VDD and VREF), pedal ring feed | C1 10 uF, C29 1 uF, C24/C27/C28 100 nF |

Source: PCB. The ADC's reference is AVDD (U3 pins 15 and 16), so readings are ratiometric to
the pots' supply.

Current: 20 LEDs at full white draw an estimated 0.72-0.81 A (design notes), more than a USB 2.0
port supplies. There is no hardware limit. The firmware caps its own estimate of total LED
current at **350 mA** (`leds.h`: `kLedCurrentCapMa = 350`, model 12 mA per colour channel at full
PWM plus 1 mA idle per LED, `kLedMaPerChannel`, `kLedIdleMa`), scaling all channels down
together when the estimate is over. Any firmware for this board should do the same.

## Analogue inputs

### ADC: MCP3208 (U3)

12-bit, 8 single-ended channels, SPI.

| Channel | Net | Source |
|---|---|---|
| CH0 | ADC0 | Mux output MUXA, buffered by U4A (MCP6002 voltage follower), 100 R (R7), 1 nF (C25) to GND |
| CH1 | ADC1 | Fader RV17 wiper (FADER1), buffered by U4B, 100 R (R8), 1 nF (C26) |
| CH2 | PEDAL1 | Pedal jack J3 |
| CH3 | PEDAL2 | Pedal jack J4 |
| CH4-CH7 | GND | Tied to ground |

Sources: PCB (U3 pins 1-8, U4, R7, R8, C25, C26) and `board_table.h` (`kAdcChMux = 0`,
`kAdcChDirect = {1, 2, 3}` for fader, pedal 1, pedal 2). They agree.

SPI settings (`proto_hal.cpp`, `board_table.h`):

- SPI0, mode 0 (CPOL 0, CPHA 0), MSB first, 8-bit transfers, **1 MHz** (`kAdcSpiHz`). Keep the
  clock at or below 1 MHz at 3.3 V.
- One conversion is one 24-clock frame (three bytes) with /CS held **low for the whole frame**,
  which is why /CS is a plain GPIO. Transmit `0x06 | (ch >> 2)`, `(ch & 3) << 6`, `0x00`; the
  result is `((rx[1] & 0x0F) << 8) | rx[2]`.
- /CS must then stay **high at least 500 ns** before the next frame (`kAdcCsHighNs`; the firmware
  computes a busy-wait in CPU cycles from the system clock at start-up).

### Pot multiplexer: CD74HC4067 (U1)

16:1 analogue mux powered from AVDD, enable pin tied to GND (always on), common output MUXA to
the buffer on ADC CH0.

| Mux address (S3..S0) | Mux input | Net | Pot | Position |
|---|---|---|---|---|
| 0 | I0 (pin 9) | POT1 | RV1 | row 1, column 1 (top left) |
| 1 | I1 (pin 8) | POT2 | RV2 | row 1, column 2 |
| 2 | I2 (pin 7) | POT3 | RV3 | row 1, column 3 |
| 3 | I3 (pin 6) | POT4 | RV4 | row 1, column 4 |
| 4 | I4 (pin 5) | POT5 | RV5 | row 2, column 1 |
| 5 | I5 (pin 4) | POT6 | RV6 | row 2, column 2 |
| 6 | I6 (pin 3) | POT7 | RV7 | row 2, column 3 |
| 7 | I7 (pin 2) | POT8 | RV8 | row 2, column 4 |
| 8 | I8 (pin 23) | POT9 | RV9 | row 3, column 1 |
| 9 | I9 (pin 22) | POT10 | RV10 | row 3, column 2 |
| 10 | I10 (pin 21) | POT11 | RV11 | row 3, column 3 |
| 11 | I11 (pin 20) | POT12 | RV12 | row 3, column 4 |
| 12 | I12 (pin 19) | POT13 | RV13 | row 4, column 1 |
| 13 | I13 (pin 18) | POT14 | RV14 | row 4, column 2 |
| 14 | I14 (pin 17) | POT15 | RV15 | row 4, column 3 |
| 15 | I15 (pin 16) | POT16 | RV16 | row 4, column 4 (bottom right) |

Rule: **mux address n = knob n + 1 (RVn+1), row-major from the top left.** Sources: PCB (U1 pad
nets, RV1-RV16 positions: 4 x 4 grid at 25 mm pitch, RV1 top left, RV4 top right) and
`board_table.h` ("mux address = AnalogId"). The mux pin-to-input mapping is the CD74HC4067's
standard pinout (see [Not verified](#not-verified)).

Address lines S0-S3 are GP6-GP9 in order, so the address is written in one go:
`gpio_put_masked(0xF << 6, n << 6)` (`kMuxMask` in `board_table.h`).

Each pot runs from GND (pin 1) to AVDD (pin 3) with its wiper (pin 2) on the mux and 10 nF to GND
(C5-C20). The pot and fader metal frames are on GND.

**Settling.** After changing the address, wait 100-150 us or throw away the first conversion
before reading (design notes). The firmware throws one away (`scanAnalog()` in
`proto_hal.cpp`); it also leaves the address at 0 between scans so knob 1 settles during the
rest of the loop.

### Fader and pedals

| Input | Wiring (PCB) | ADC channel |
|---|---|---|
| Fader RV17 (Alps RS6011SP, 10k linear, 60 mm) | GND to AVDD, wiper FADER1 with 10 nF (C21), buffered by U4B | CH1 |
| Pedal 1, jack J3 | Tip through 1 k (R2) to PEDAL1, 100 k (R3) to GND, 10 nF (C22); ring through 470 R (R1) to AVDD; sleeve GND | CH2 |
| Pedal 2, jack J4 | Tip through 1 k (R5) to PEDAL2, 100 k (R6) to GND, 10 nF (C23); ring through 470 R (R4) to AVDD; sleeve GND | CH3 |

So a pedal is a pot with its wiper on the tip and its top on the ring. With nothing plugged in
the input reads about 0. Calibrate each pedal's minimum and maximum. There is no clamp: never
connect CV or audio.

### Ranges

The op-amp buffer does not reach the rails: pots and fader read roughly **40 to 4055**, not 0 to
4095 (`firmware/README.md`, hardware test; also the default `calibration` in `CONFIG.md`).
Scale in firmware.

### Analog ids in the core

`firmware/lib/core/src/boards/density_proto.h` and `board_table.h`: AnalogId 0-15 = knobs
RV1-RV16, 16 = fader, 17 = pedal 1, 18 = pedal 2. Knob i sits over pad i (`kProtoPadUnder`).

## Switches and encoder: 74HC165 chain

Three 74HC165 parallel-in shift registers, powered from 3V3, daisy-chained:

```
GP12 (SR_DATA) ◄── U5 Q7    U5 DS ◄── U6 Q7 (SR_CH1)    U6 DS ◄── U7 Q7 (SR_CH2)    U7 DS = GND
```

/PL (pin 1) of all three is SR_LOAD (GP11), CP (pin 2) is SR_CLK (GP10), and the clock-inhibit
pin (pin 15) is tied to GND on all three. Every input has a 10 k pull-up to 3V3 (resistor packs
RN1-RN6) and the switch pulls it to GND, so **pressed = 0**. Source: PCB.

### Bit map

Reading: pulse /PL low then high; Q7 of U5 then already shows the first bit (U5 D7); each
rising edge on CP shifts the next bit out. The firmware samples SR_DATA *before* each rising
edge and shifts it into a word MSB first (`InputSampler::readChain` in `inputs.cpp`).

| Clock (bit read) | Word bit | Chip input | Signal | Idle value |
|---|---|---|---|---|
| 0 (before first clock) | 23 | U5 D7 | BTN8 | 1 |
| 1 | 22 | U5 D6 | BTN7 | 1 |
| 2 | 21 | U5 D5 | BTN6 | 1 |
| 3 | 20 | U5 D4 | BTN5 | 1 |
| 4 | 19 | U5 D3 | BTN4 | 1 |
| 5 | 18 | U5 D2 | BTN3 | 1 |
| 6 | 17 | U5 D1 | BTN2 | 1 |
| 7 | 16 | U5 D0 | BTN1 | 1 |
| 8 | 15 | U6 D7 | BTN16 | 1 |
| 9 | 14 | U6 D6 | BTN15 | 1 |
| 10 | 13 | U6 D5 | BTN14 | 1 |
| 11 | 12 | U6 D4 | BTN13 | 1 |
| 12 | 11 | U6 D3 | BTN12 | 1 |
| 13 | 10 | U6 D2 | BTN11 | 1 |
| 14 | 9 | U6 D1 | BTN10 | 1 |
| 15 | 8 | U6 D0 | BTN9 | 1 |
| 16 | 7 | U7 D7 | spare (SR_SPARE, pulled up) | always 1 |
| 17 | 6 | U7 D6 | ENC_SW (encoder push) | 1 |
| 18 | 5 | U7 D5 | ENC_B | 0 or 1 (encoder position) |
| 19 | 4 | U7 D4 | ENC_A | 0 or 1 (encoder position) |
| 20 | 3 | U7 D3 | BTN20 | 1 |
| 21 | 2 | U7 D2 | BTN19 | 1 |
| 22 | 1 | U7 D1 | BTN18 | 1 |
| 23 | 0 | U7 D0 | BTN17 | 1 |
| 24 (extra) | - | U7 DS | GND | always 0 |

Sources: PCB (74HC165 pads: D0-D7 are pins 11, 12, 13, 14, 3, 4, 5, 6) and `board_table.h`
(`kPadBit`, `kBitEncA = 4`, `kBitEncB = 5`, `kBitEncSw = 6`, `kBitSpare = 7`). They agree.
With nothing pressed the word reads `0xFFFFFF` apart from the encoder A/B bits.

**Chain check** (`InputSampler::chainCheck`): clock 25 bits; the spare bit must read 1 and the
25th bit 0. Either wrong means a broken chain.

### Which switch is which

| Signal | Switch | Position |
|---|---|---|
| BTN1-BTN16 | SW1-SW16 | Under RV1-RV16: same row-major order as the knobs. Each switch centre is about 9.5 mm below and 2.45 mm left of its pot's shaft (from the footprint geometry). |
| BTN17-BTN20 | SW17-SW20 | The column of four under the encoder, top to bottom, 7 mm pitch. |

Source: PCB footprint positions. In the core, pad *n* (PadId n-1) is BTNn.

### Sampling, debounce

- The firmware reads the chain from a 4 kHz timer interrupt (`kInputSampleHz`, `inputs.h`). Poll
  at 2 kHz or faster so the encoder is not missed (design notes).
- 74HC165 timing: about 15 CPU cycles (100 ns at 150 MHz) per half clock period is used
  (`kHalfPeriodCycles`, `inputs.cpp`); one 24-bit read takes about 6-8 us.
- No hardware debounce on the switches. The firmware debounces every switch and the encoder
  push for **5 ms** (`kDebounceMs`; 20 consecutive samples at 4 kHz).
- The encoder A and B lines have 10 nF to GND (C30, C31) besides their pull-ups.

### Encoder

Alps EC11E15244B2: 30 detents, 15 pulses per turn, so **two quadrature edges per detent**, with
rest positions at A/B = 00 and 11 (`kEncoderEdgesPerDetent = 2`, `input_logic.h`). Common pin C
and the switch's second pin are on GND.

**Direction.** On the first assembled board (checked 2026-12-01) clockwise counted *down* with A
and B taken as wired, so the firmware swaps them: `kEncoderReverse = true` in `board_table.h`.
In the firmware's decoder (`QuadratureDecoder`, `input_logic.h`) the state is
`(B << 1) | A` with the swap, and the sequence 00, 01, 11, 10 counts up. Put plainly:
**clockwise is the direction in which ENC_A changes before ENC_B.** If you write your own
decoder, check it against a real turn.

## LEDs

| Item | Value | Source |
|---|---|---|
| Type | OPSCO SK6812MINI-RV (addressable RGB, single-wire) | PCB, BOM |
| Count | 20, one to the right of each switch, LED centre 7.5 mm right of the switch centre at the same height | PCB positions |
| Supply | +5V (USB), 100 nF beside each | PCB |
| Data | GP13 (3.3 V) to 74AHCT1G125 (U8, powered from 5 V, output enable tied to GND), then 33 R (R9) to D1's DIN | PCB |
| Colour order | **GRB**, 8 bits each, MSB first | `leds.cpp` (`startFrame()`) |
| Bit timing | 800 kHz; 0 bit high 375 ns, low 875 ns; 1 bit high 625 ns, low 625 ns | `sk6812.pio` |
| Frame | 20 x 24 bits = 600 us on the wire, then at least 80 us low to latch; the firmware starts a new frame at most every 700 us | `leds.cpp` |
| Gamma | 2.2, applied in the driver | `leds.h` |
| Current cap | 350 mA estimated total (see [Power](#power)) | `leds.h` |

The LEDs' power-up state is not defined: send an all-off frame first thing at boot (the firmware
does).

### Chain order

The chain starts at the bottom right of the pot block and snakes upward, so chain position is
not pad number:

| Chain position | LED | Beside |
|---|---|---|
| 1-4 | D1-D4 | BTN16, BTN15, BTN14, BTN13 (bottom row, right to left) |
| 5-8 | D5-D8 | BTN9, BTN10, BTN11, BTN12 (third row, left to right) |
| 9-12 | D9-D12 | BTN8, BTN7, BTN6, BTN5 (second row, right to left) |
| 13-16 | D13-D16 | BTN1, BTN2, BTN3, BTN4 (top row, left to right) |
| 17-20 | D17-D20 | BTN17, BTN18, BTN19, BTN20 (bank column, top to bottom) |

Sources: PCB (D1 DIN = LED_DIN, each DOUT to the next DIN, D20 DOUT = LED_END; each LED matched
to the switch 7.5 mm to its left) and `board_table.h` (`kChainToPad`). They agree. Test points:
LED_DIN (TP8) is the data into D1, LED_END (TP9) the data out of D20.

## Displays

| Item | Value | Source |
|---|---|---|
| Modules | Two 0.96" SSD1306, 128 x 64, I2C, 4-pin header | PCB (J1, J2), `board_table.h` |
| Bus | I2C1: SDA GP14, SCL GP15, **400 kHz**, 4.7 k pull-ups to 3V3 (R10, R11) on the board | PCB, `board_table.h`, `oled.cpp` |
| Addresses | Display 1 **0x3C**, display 2 **0x3D** (one module must be re-addressed) | `board_table.h` (`kDisplayAddr`) |
| Header pins | 1 and 2: power (set by jumpers), 3 SCL, 4 SDA | PCB |
| Reset | No reset line; modules reset at power-up | `oled.cpp` (no reset pin passed) |
| Charge pump | Internal (`SSD1306_SWITCHCAPVCC`) | `oled.cpp` |

**Power jumpers** (PCB). Each module position has two three-pad solder jumpers, delivered with
pads 1-2 bridged:

| Jumper | Pad 1 | Pad 2 (common) | Pad 3 | As delivered |
|---|---|---|---|---|
| JP1 | GND | J1 pin 1 | 3V3 | J1 pin 1 = GND |
| JP2 | 3V3 | J1 pin 2 | GND | J1 pin 2 = 3V3 |
| JP3 | GND | J2 pin 1 | 3V3 | J2 pin 1 = GND |
| JP4 | 3V3 | J2 pin 2 | GND | J2 pin 2 = 3V3 |

To swap a module's power pins, cut the 1-2 bridge on both of its jumpers, then bridge 2-3. Never
bridge 2-3 before cutting 1-2: that shorts 3V3 to GND. The jumpers are under the modules.

A full 1 KB frame takes about 25 ms at 400 kHz, so the bus moves about 40 frames a second in
total; the firmware pushes frames from the second core so I2C never stalls the scan
(`firmware/README.md`, `oled.cpp`). Either display may be absent; probe each address and carry
on without it.

## USB

The module's USB-C is the only USB connection. The firmware presents one composite device: a
CDC serial port (configuration upload, log) and a class-compliant USB-MIDI port. Product name
`Density` (`kUsbName`, `proto_hal.cpp`); vendor id 0x2E8A, arduino-pico's default
(`firmware/tools/density_config.py`). Firmware updates use the RP2350's ROM bootloader: hold
BOOT while plugging in, or reset into it from firmware.

## Test points

Each has its net name printed beside it on the front; the TP numbers are only in the design
files. Source: PCB.

| Label | TP | Net | Where |
|---|---|---|---|
| MUXA | TP5 | MUXA | Block of six between RV6 and RV7: mux output |
| ADC0 | TP6 | ADC0 | same block: buffered input to ADC CH0 |
| ADC1 | TP7 | ADC1 | same block: buffered input to ADC CH1 |
| SCK | TP13 | ADC_SCK | same block |
| MISO | TP14 | ADC_MISO | same block |
| AVDD | TP3 | AVDD | same block |
| 5V | TP1 | +5V | Between RV7 and RV8 |
| 3V3 | TP2 | +3V3 | same group |
| GND | TP4 | GND | same group |
| SR_DATA | TP10 | SR_DATA | same group |
| SCL | TP11 | SCL | Left of the module |
| SDA | TP12 | SDA | Left of the module |
| LED_DIN | TP8 | LED_DIN | Below U8: data into the first LED |
| LED_END | TP9 | LED_END | Right edge by the bottom pad of the bank column: data out of the last LED |

## Timing summary

| What | Constraint or figure | Source |
|---|---|---|
| ADC SPI clock | at most 1 MHz at 3.3 V | `board_table.h`, design notes |
| ADC /CS | low for the whole 24-clock frame; high at least 500 ns between frames | `proto_hal.cpp`, `proto_hal.h` |
| Mux settling | 100-150 us after an address change, or one discarded conversion | design notes, `proto_hal.cpp` |
| Full analogue scan | 34 conversions (16 knobs + 15 discarded + fader + 2 pedals, knob 1 not discarded), about 0.86-0.9 ms, estimated | `firmware/README.md`, `proto_hal.cpp` |
| Shift-register sampling | 4 kHz timer (at least 2 kHz needed for the encoder) | `inputs.h`, design notes |
| Debounce | 5 ms | `inputs.h` |
| LED frame | 600 us + latch; at most one frame per 700 us | `leds.cpp` |
| I2C | 400 kHz; about 25 ms per full display frame | `board_table.h`, `firmware/README.md` |

## Gotchas

- **Keep GP5 (ADC /CS) and GP11 (SR /PL) as plain GPIOs.** Hardware chip-select would rise
  between bytes and break the ADC frame.
- **Discard a conversion after changing the mux address**, or knobs bleed into each other.
- **Do not expect 0-4095** from pots and fader: about 40-4055.
- **Cap LED current.** Full white on all 20 is about three-quarters of an amp on an unfused USB
  rail.
- **Swap encoder A and B** (or invert the count): clockwise counts down as wired.
- **Spare bit and 25th bit** give a free chain check: U7 D7 always 1, the bit after the 24th
  always 0.
- **Display addresses**: both modules usually ship at 0x3C; one must be moved to 0x3D.
- **Writing flash stalls everything** with arduino-pico's LittleFS: interrupts are off and the
  second core is paused during each erase/program, so inputs, USB and displays pause for tens of
  milliseconds per file (`firmware/README.md`, `proto_hal.cpp`).
- **Pedal inputs read 0 when empty**, and have no protection.

## Not verified

These were not confirmed from the files listed above:

- **Chip pin functions.** The mapping of package pins to functions (CD74HC4067 I0-I15 and S0-S3,
  MCP3208 CH0-CH7 and SPI pins, 74HC165 D0-D7, Q7, DS, /PL, CP and clock inhibit, MCP6002
  inputs and outputs, 74AHCT1G125 pins) is the parts' standard pinout as used by the KiCad
  symbols; it was not re-checked against the datasheets for this page. The design review notes
  record that every chip pin was checked against the datasheets before ordering, and the
  firmware behaving correctly on the real board supports the shift-register, LED and ADC
  mappings.
- **Which module is display 1.** The firmware tells the displays apart only by address. That the
  left header (J1) is display 1 at 0x3C and the right (J2) display 2 at 0x3D follows the
  simulator's drawing (`hardware/density-proto/board/layout.json`), not the circuit.
- **Encoder direction in words.** "ENC_A changes before ENC_B when turning clockwise" is derived
  from the firmware's decoder table and `kEncoderReverse = true`; it was not measured.
- **Pedal inputs** have not been reported tested on the assembled boards.
- **Current figures**: the 0.72-0.81 A full-white figure and the 12 mA-per-channel model are
  estimates; LED current was not measured. The module's 3V3 regulator rating was not checked.
- **Timing figures** in the summary are the firmware's estimates (`firmware/README.md`, "Timing
  (estimated, not measured)"), except where they are datasheet limits.
- **Module extras**: anything on the RP2350-Zero itself that is not on the board's nets (for
  example an on-module RGB LED) is not described here.
