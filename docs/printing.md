# 3D printing

The prototype uses printed pad caps with light pipes and a printed case. The design files
(Fusion 360 sources, STL and 3MF) will go in
[`hardware/density-proto/print/`](https://github.com/mo-seph/density/tree/main/hardware/density-proto/print);
until then this page records what is known about the board that the parts must fit.

For case design, use the 3D model of the assembled board,
[`hardware/density-proto/fab/density_proto_assembled.step`](https://github.com/mo-seph/density/blob/main/hardware/density-proto/fab/density_proto_assembled.step).
It has the maker's own model of the fader and block models of the other tall parts.

## Board facts the parts must fit

| Item | Fact |
|---|---|
| Board | 125 x 130 mm, 1.6 mm thick, all parts on the front |
| Mounting | Six M3 holes. No copper within 3.5 mm of each hole centre on the front and back, so screw heads and standoffs are electrically isolated from ground and every signal. |
| Pots | Alps RK09K, 20 mm flat shaft, 4 x 4 grid at 25 mm pitch |
| Encoder | Alps EC11E, 20 mm flat shaft, with push switch |
| Fader | Alps RS6011SP, 60 mm travel |
| Pads | 6 x 6 mm tact switches. The switch body under each pot starts 6.95 mm from the pot's shaft centre. |
| Pad LEDs | SK6812MINI-RV, centre **7.5 mm to the right of each switch centre, at the same height**, on every pad. One cap covers both the switch and its LED. |
| Knobs | A knob wider than about 13 mm overhangs the switch below it. |
| Fader cap | With the lever at the top of its travel, a cap longer than about 16 mm overhangs the bottom pad and LED of the column above the fader. |
| Pedal jacks | The 3.5 mm jacks' 2 mm collar overhangs the top edge of the board by about 1.6 mm. |
| Microcontroller module | RP2350-Zero at the top edge, USB-C pointing up. Its BOOT and RUN buttons are on top of the module and need to be reachable through the case (BOOT is needed for the first flash). |
| Displays | Two 0.96" OLED modules on 4-pin headers at the top left and top right. Solder jumpers JP1-JP4 are underneath them. |

<!-- TODO owner: heights above the board of the pot shaft tops, the encoder shaft top, the fader lever top, the switch actuator and the display glass. Not in the design notes. -->

## Pad caps and light pipes

<!-- TODO owner: describe the cap: how it presses the switch, how the light pipe reaches the LED 7.5 mm to the right, wall thickness, clearance to the knob above. -->
<!-- TODO owner: file names (Fusion, STL, 3MF), how many to print (20). -->

## Case

<!-- TODO owner: parts of the case, how it fixes to the six M3 holes, cut-outs (USB-C, pedal jacks, displays, BOOT/RUN access), screws and standoffs used. -->

## Materials and print settings

<!-- TODO owner: material and colour for caps (translucent?) and case, layer height, infill, supports, orientation, printer used. -->
