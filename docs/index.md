# Density

Density is an open-hardware USB-MIDI controller: a dense grid of knobs, each with a lit pad
under it, plus a fader, an encoder, two small screens and pedal inputs. The boards are
designed in KiCad to be made and assembled by JLCPCB's Economic assembly service, with every
part on the front, so the only soldering left is the plug-in microcontroller module and the
two displays.

![The Density prototype in its printed case: 16 knobs with lit pads, two screens, bank pads, encoder and fader](assets/density_proto_angle.jpg)

![The prototype from above, showing names from Ableton Live on the left screen and the bank list on the right](assets/density_proto_front.jpg)

The board inside, as a 3D render:

![3D render of the Density prototype board](assets/density_proto_3d.png)

*The 125 x 130 mm prototype board (render; photos of finished units to follow).*

[Open the configurator](configurator.md){ .md-button .md-button--primary }
[Get started](getting-started.md){ .md-button }

## What it does

- **Controls.** The prototype has 16 knobs, each with a push pad and an RGB light, one 60 mm
  fader, four bank pads, a push encoder, two 128 x 64 OLED displays and two expression-pedal
  inputs.
- **USB MIDI.** It is a class-compliant USB-MIDI device, so it needs no driver. The same USB
  cable carries a serial port used to load its configuration.
- **Configuration in a file.** What every control sends (CC or note, channel, number), how the
  pad lights behave, and the banks (up to 8, each with a name and a colour) are set in a JSON
  file stored on the board. Knobs can wait to be "picked up" after a bank change, and the
  pads show which way to turn.
- **Configurator in the browser.** The [configurator](configurator.md) edits that file, checks it
  with the firmware's own loader, simulates the board (it runs the real firmware core compiled
  to WebAssembly), uploads the file over USB (Chrome or Edge), and can mirror a connected
  board's state through Web MIDI.
- **Ableton Live.** A Live remote script sends device and parameter names to the screens over
  SysEx (see [Ableton Live](live.md)). The script is not published yet.

## Boards

| Board | Status |
|---|---|
| Density prototype, 125 x 130 mm | Two made and assembled by JLCPCB (November 2026). Everything works; in daily use with Ableton Live. About EUR 90 per working board in a small order, without the microcontroller module, displays, knobs or printed parts. [Hardware README](https://github.com/mo-seph/density/blob/main/hardware/density-proto/README.md) |
| Density Large B3, 308 x 204 mm | In development, not manufactured. Available in the configurator's simulator only. |

## Where to go next

- [Getting started](getting-started.md): from ordering boards to a working controller.
- [Configuration](configuration.md): every option in `config.json`.
- [Electrical reference](electrical.md): pins, buses and timing, for writing your own firmware.
- [3D printing](printing.md): caps with light pipes, and the case.
- [Making a new board](new-board.md): hardware and software steps, and the branch policy.
- Source: <https://github.com/mo-seph/density>

## Licence

Hardware CERN-OHL-P-2.0; firmware, configurator and scripts MIT; documentation CC BY 4.0.
See [`LICENSE`](https://github.com/mo-seph/density/blob/main/LICENSE).
