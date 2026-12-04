# Density Large B3: control numbering

Generated from the Large B3 KiCad project, which is in development (not manufactured) and not yet published, so this file
is maintained as a checked-in file for now. Keep it in step with `density_large_b3.h` and `web/boards/large_b3.json`.
Nothing is printed on the B3 board yet, so these numbers are defined here. They are what `config.json` means by
`knobN`, `faderN`, `pedalN` and `padN` on this board (see `firmware/CONFIG.md`), and what the simulator shows.

Rule: by function row, left to right, so a row is one run (`knob13-16` is the top row of the return block).

Counts: 28 knobs, 13 faders, 2 pedals (43 analog controls); 115 pads, of which 108 have a light (pads 109-115 are buttons without one); 5 encoders with push switches; 4 displays.

| Runs | What |
|---|---|
| knob1-8 | channel knobs, channels 1-8 (pad *n* under knob *n*) |
| knob9-12 | the knob above each return fader, returns 1-4 (no pad) |
| knob13-28 | the 4 x 4 return block, row by row from the top; row *r* = knob(13+4(r-1))..+3, returns 1-4 |
| fader1-8, fader9-12, fader13 | channel faders, return faders, master fader |
| pedal1-2 | jacks J5 (left), J6 |
| pad1-8 | pad under each channel knob |
| pad9-64 | clip pads, 7 rows of 8: row *r* = pad(9+8(r-1))..+7 |
| pad65-80 | return block pads, under knobs 13-28 (pad 65 under knob 13, ...) |
| pad81-96 | master bank, 8 rows of 2 (A left, B right) |
| pad97-100 | right of the master fader, top down |
| pad101-106 | bank pads between the return faders: upper row left to right, then lower row |
| pad107-108 | the two pads by the navigation cross, upper then lower |
| pad109-115 | no light: navigation left, right, up, down; shift 1, shift 2, master shift |
| encoders 1-5 | above displays 1-4, then the master encoder (only encoder 1 drives the UI today) |
| displays 1-4 | left to right; modules mounted turned 90 degrees, header on the left: the picture reads bottom to top |

Analog ids in the core: knobs 0-27, faders 28-40, pedals 41-42. Pad ids are pad number - 1.

## Every control

| Selector | Part | Where | Pad under it / light |
|---|---|---|---|
| knob1 | RV1 | channel 1 knob | pad1 |
| knob2 | RV2 | channel 2 knob | pad2 |
| knob3 | RV3 | channel 3 knob | pad3 |
| knob4 | RV4 | channel 4 knob | pad4 |
| knob5 | RV5 | channel 5 knob | pad5 |
| knob6 | RV6 | channel 6 knob | pad6 |
| knob7 | RV7 | channel 7 knob | pad7 |
| knob8 | RV8 | channel 8 knob | pad8 |
| knob9 | RV21 | return 1 knob above the fader | - |
| knob10 | RV26 | return 2 knob above the fader | - |
| knob11 | RV31 | return 3 knob above the fader | - |
| knob12 | RV36 | return 4 knob above the fader | - |
| knob13 | RV22 | return 1 block row 1 | pad65 |
| knob14 | RV27 | return 2 block row 1 | pad66 |
| knob15 | RV32 | return 3 block row 1 | pad67 |
| knob16 | RV37 | return 4 block row 1 | pad68 |
| knob17 | RV23 | return 1 block row 2 | pad69 |
| knob18 | RV28 | return 2 block row 2 | pad70 |
| knob19 | RV33 | return 3 block row 2 | pad71 |
| knob20 | RV38 | return 4 block row 2 | pad72 |
| knob21 | RV24 | return 1 block row 3 | pad73 |
| knob22 | RV29 | return 2 block row 3 | pad74 |
| knob23 | RV34 | return 3 block row 3 | pad75 |
| knob24 | RV39 | return 4 block row 3 | pad76 |
| knob25 | RV25 | return 1 block row 4 | pad77 |
| knob26 | RV30 | return 2 block row 4 | pad78 |
| knob27 | RV35 | return 3 block row 4 | pad79 |
| knob28 | RV40 | return 4 block row 4 | pad80 |
| fader1 | RV9 | channel 1 fader | - |
| fader2 | RV10 | channel 2 fader | - |
| fader3 | RV11 | channel 3 fader | - |
| fader4 | RV12 | channel 4 fader | - |
| fader5 | RV13 | channel 5 fader | - |
| fader6 | RV14 | channel 6 fader | - |
| fader7 | RV15 | channel 7 fader | - |
| fader8 | RV16 | channel 8 fader | - |
| fader9 | RV17 | return 1 fader | - |
| fader10 | RV18 | return 2 fader | - |
| fader11 | RV19 | return 3 fader | - |
| fader12 | RV20 | return 4 fader | - |
| fader13 | RV41 | master fader | - |
| pedal1 | J5 | pedal jack 1 (PEDAL1, ADC CH4) | - |
| pedal2 | J6 | pedal jack 2 (PEDAL2, ADC CH5) | - |
| pad1 | SW1 | channel 1, under the knob | D1 |
| pad2 | SW9 | channel 2, under the knob | D9 |
| pad3 | SW17 | channel 3, under the knob | D17 |
| pad4 | SW25 | channel 4, under the knob | D25 |
| pad5 | SW33 | channel 5, under the knob | D33 |
| pad6 | SW41 | channel 6, under the knob | D41 |
| pad7 | SW49 | channel 7, under the knob | D49 |
| pad8 | SW57 | channel 8, under the knob | D57 |
| pad9 | SW2 | channel 1 clip 1 | D2 |
| pad10 | SW10 | channel 2 clip 1 | D10 |
| pad11 | SW18 | channel 3 clip 1 | D18 |
| pad12 | SW26 | channel 4 clip 1 | D26 |
| pad13 | SW34 | channel 5 clip 1 | D34 |
| pad14 | SW42 | channel 6 clip 1 | D42 |
| pad15 | SW50 | channel 7 clip 1 | D50 |
| pad16 | SW58 | channel 8 clip 1 | D58 |
| pad17 | SW3 | channel 1 clip 2 | D3 |
| pad18 | SW11 | channel 2 clip 2 | D11 |
| pad19 | SW19 | channel 3 clip 2 | D19 |
| pad20 | SW27 | channel 4 clip 2 | D27 |
| pad21 | SW35 | channel 5 clip 2 | D35 |
| pad22 | SW43 | channel 6 clip 2 | D43 |
| pad23 | SW51 | channel 7 clip 2 | D51 |
| pad24 | SW59 | channel 8 clip 2 | D59 |
| pad25 | SW4 | channel 1 clip 3 | D4 |
| pad26 | SW12 | channel 2 clip 3 | D12 |
| pad27 | SW20 | channel 3 clip 3 | D20 |
| pad28 | SW28 | channel 4 clip 3 | D28 |
| pad29 | SW36 | channel 5 clip 3 | D36 |
| pad30 | SW44 | channel 6 clip 3 | D44 |
| pad31 | SW52 | channel 7 clip 3 | D52 |
| pad32 | SW60 | channel 8 clip 3 | D60 |
| pad33 | SW5 | channel 1 clip 4 | D5 |
| pad34 | SW13 | channel 2 clip 4 | D13 |
| pad35 | SW21 | channel 3 clip 4 | D21 |
| pad36 | SW29 | channel 4 clip 4 | D29 |
| pad37 | SW37 | channel 5 clip 4 | D37 |
| pad38 | SW45 | channel 6 clip 4 | D45 |
| pad39 | SW53 | channel 7 clip 4 | D53 |
| pad40 | SW61 | channel 8 clip 4 | D61 |
| pad41 | SW6 | channel 1 clip 5 | D6 |
| pad42 | SW14 | channel 2 clip 5 | D14 |
| pad43 | SW22 | channel 3 clip 5 | D22 |
| pad44 | SW30 | channel 4 clip 5 | D30 |
| pad45 | SW38 | channel 5 clip 5 | D38 |
| pad46 | SW46 | channel 6 clip 5 | D46 |
| pad47 | SW54 | channel 7 clip 5 | D54 |
| pad48 | SW62 | channel 8 clip 5 | D62 |
| pad49 | SW7 | channel 1 clip 6 | D7 |
| pad50 | SW15 | channel 2 clip 6 | D15 |
| pad51 | SW23 | channel 3 clip 6 | D23 |
| pad52 | SW31 | channel 4 clip 6 | D31 |
| pad53 | SW39 | channel 5 clip 6 | D39 |
| pad54 | SW47 | channel 6 clip 6 | D47 |
| pad55 | SW55 | channel 7 clip 6 | D55 |
| pad56 | SW63 | channel 8 clip 6 | D63 |
| pad57 | SW8 | channel 1 clip 7 | D8 |
| pad58 | SW16 | channel 2 clip 7 | D16 |
| pad59 | SW24 | channel 3 clip 7 | D24 |
| pad60 | SW32 | channel 4 clip 7 | D32 |
| pad61 | SW40 | channel 5 clip 7 | D40 |
| pad62 | SW48 | channel 6 clip 7 | D48 |
| pad63 | SW56 | channel 7 clip 7 | D56 |
| pad64 | SW64 | channel 8 clip 7 | D64 |
| pad65 | SW65 | return 1 block row 1 | D65 |
| pad66 | SW69 | return 2 block row 1 | D69 |
| pad67 | SW73 | return 3 block row 1 | D73 |
| pad68 | SW77 | return 4 block row 1 | D77 |
| pad69 | SW66 | return 1 block row 2 | D66 |
| pad70 | SW70 | return 2 block row 2 | D70 |
| pad71 | SW74 | return 3 block row 2 | D74 |
| pad72 | SW78 | return 4 block row 2 | D78 |
| pad73 | SW67 | return 1 block row 3 | D67 |
| pad74 | SW71 | return 2 block row 3 | D71 |
| pad75 | SW75 | return 3 block row 3 | D75 |
| pad76 | SW79 | return 4 block row 3 | D79 |
| pad77 | SW68 | return 1 block row 4 | D68 |
| pad78 | SW72 | return 2 block row 4 | D72 |
| pad79 | SW76 | return 3 block row 4 | D76 |
| pad80 | SW80 | return 4 block row 4 | D80 |
| pad81 | SW87 | master bank row 1 A | D87 |
| pad82 | SW88 | master bank row 1 B | D88 |
| pad83 | SW89 | master bank row 2 A | D89 |
| pad84 | SW90 | master bank row 2 B | D90 |
| pad85 | SW91 | master bank row 3 A | D91 |
| pad86 | SW92 | master bank row 3 B | D92 |
| pad87 | SW93 | master bank row 4 A | D93 |
| pad88 | SW94 | master bank row 4 B | D94 |
| pad89 | SW95 | master bank row 5 A | D95 |
| pad90 | SW96 | master bank row 5 B | D96 |
| pad91 | SW97 | master bank row 6 A | D97 |
| pad92 | SW98 | master bank row 6 B | D98 |
| pad93 | SW99 | master bank row 7 A | D99 |
| pad94 | SW100 | master bank row 7 B | D100 |
| pad95 | SW101 | master bank row 8 A | D101 |
| pad96 | SW102 | master bank row 8 B | D102 |
| pad97 | SW106 | right of the master fader, 1 from the top | D106 |
| pad98 | SW105 | right of the master fader, 2 from the top | D105 |
| pad99 | SW103 | right of the master fader, 3 from the top | D103 |
| pad100 | SW104 | right of the master fader, 4 from the top | D104 |
| pad101 | SW81 | bank pad between returns 1 and 2, upper | D81 |
| pad102 | SW83 | bank pad between returns 2 and 3, upper | D83 |
| pad103 | SW85 | bank pad between returns 3 and 4, upper | D85 |
| pad104 | SW82 | bank pad between returns 1 and 2, lower | D82 |
| pad105 | SW84 | bank pad between returns 2 and 3, lower | D84 |
| pad106 | SW86 | bank pad between returns 3 and 4, lower | D86 |
| pad107 | SW113 | by the navigation cross, upper | D107 |
| pad108 | SW114 | by the navigation cross, lower | D108 |
| pad109 | SW109 | navigation left | no light |
| pad110 | SW110 | navigation right | no light |
| pad111 | SW111 | navigation up | no light |
| pad112 | SW112 | navigation down | no light |
| pad113 | SW108 | shift 1 (right of encoder 5) | no light |
| pad114 | SW115 | shift 2 (between channels and returns) | no light |
| pad115 | SW107 | master shift (left of encoder 5) | no light |
| encoder 1 | ENC1 | encoder 1 (above display 1) | - |
| encoder 2 | ENC2 | encoder 2 (above display 2) | - |
| encoder 3 | ENC3 | encoder 3 (above display 3) | - |
| encoder 4 | ENC4 | encoder 4 (above display 4) | - |
| encoder 5 | ENC5 | encoder 5 (master) | - |
| display 1 | J1 | header left, picture turned 90 degrees counter-clockwise | - |
| display 2 | J2 | header left, picture turned 90 degrees counter-clockwise | - |
| display 3 | J3 | header left, picture turned 90 degrees counter-clockwise | - |
| display 4 | J4 | header left, picture turned 90 degrees counter-clockwise | - |
