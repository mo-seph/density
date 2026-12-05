# Density firmware: design

One firmware for a family of USB-MIDI controllers. What a board *has* is fixed at compile time; what the controls *do* comes from a JSON file read at boot.

## Layers

```
src/main.cpp                glue: build Hal, load config, run loop
src/board/                  one folder per board: pin table + drivers implementing Hal   (Arduino code lives only here and in main)
lib/core/                   portable C++17, no Arduino headers. Builds and unit-tests on the Mac (`pio test -e native`)
  include/density/types.h     small shared types (Hsv, Rgb, ids, MidiMsg)
  include/density/hal.h       the hardware interface core code talks to
  include/density/model.h     the in-memory configuration (what the JSON becomes)
  include/density/engine_view.h  what LEDs and UI may ask of, and tell, the mapping engine
  src/...                     filter, engine, led engine, config loader, ui, names from Live (live_link, labels, ui_live; LIVE_SYSEX.md)
  src/boards/                 one header per board without pins: counts, padUnder, lit pads (shared by drivers and ../web/)
test/                       native tests, with test/support/fake_hal.h
../hardware/density-proto/board/config.json   example configuration for the 125 x 130 prototype
../web/boards/large_b3.config.json            starter configuration for Density Large B3
```

Rule: nothing in `lib/core` includes `<Arduino.h>` or touches a pin. It sees hardware only through `density::Hal`.

## Hardware as the core sees it

- **Analog controls**: knobs, faders, pedals. One flat list, `AnalogId` 0..N-1, ordered knobs, then faders, then pedals. Hal delivers raw 12-bit readings; the core does scaling, smoothing and change detection.
- **Pads**: a button with an RGB LED beside it is one thing, a *pad*. `PadId` i is both button i and LED i. The driver hides the LED chain order.
- **Encoders**: detent steps and a push switch.
- **Displays**: small monochrome framebuffers.
- **Links**: the board description says which pad sits under which analog control (prototype: knob i has pad i, for i = 0..15).

The core is sized for the largest board (`types.h`: up to 48 analog controls, 128 pads, 8 banks, 6 encoders, 6 displays). Each board has a portable description in `lib/core/src/boards/` (counts, `padUnder`, how many pads have a light; no pins), used by its driver in `src/board/` and by the browser simulator, so the numbers live in one place.

- Prototype (`density_proto`, `boards/density_proto.h`): 16 knobs, 1 fader, 2 pedals (AnalogId 0-15, 16, 17-18), 20 pads, 1 encoder, 2 displays (128 x 64). Pin facts are in `../docs/electrical.md`.
- Density Large B3 (`density_large_b3`, `boards/density_large_b3.h`, generated from the Large B3 KiCad project, which is in development, not manufactured and not yet published): 28 knobs, 13 faders, 2 pedals (AnalogId 0-27, 28-40, 41-42), 115 pads of which 108 have a light (pads 109-115 are plain buttons), 5 encoders, 4 displays mounted turned 90 degrees. Control numbering: `lib/core/src/boards/density_large_b3.md`. No hardware driver yet (simulator only).

## Behaviour

- **Banks.** N banks, each with a name and a hue. A binding is either *banked* (separate stored value and MIDI address per bank) or *global*.
- **Stored values.** Every (binding, bank) has a stored 0..1 value. It changes when the control sends, or when matching MIDI arrives from the host (so software changes are known).
- **Pickup.** After a bank change, or after the host changes a stored value, a control whose physical position differs from the stored value is *not picked up*: it sends nothing until it reaches or crosses the stored value (within a tolerance). Mode per binding: `pickup` or `jump`.
- **Smoothing.** Per analog control: scale raw to 0..1 using calibrated end stops, low-pass, then a hysteresis dead band so an untouched control sends nothing. The filter opens quickly on real movement (adaptive: more smoothing when still, less when moving). Output resolution is 7-bit by default; no message is sent unless the 7-bit value changes.
- **LEDs.** Colours are HSV everywhere in config and core. Each pad has an LED spec: `off`, `static`, `level` (brightness follows the linked control's stored value in the current bank; hue from the spec or the bank), `state` (toggle/bank-selected on or off), `midi` (set by incoming note/CC). Effects `blink` and `fade` (pulse) run locally with no MIDI. A not-picked-up control overrides its pad's LED with the pickup indicator: brightness shows the stored value, blinking, with the blink colour shifted to tell "turn up" from "turn down". Config `pickup_indicator: false` turns the indicator off (pickup still applies; the pad shows its spec). Total LED current is capped in the driver.
- **Start-up rainbow.** `lib/core/src/boot_animation.*`, run by `App`: the pads stay dark during the engine's 30 ms boot window, then a soft-edged block of colour (numLit / 5 pads long, 3 to 8) runs once along the lit pads in pad order in 1.3 s on any board, hue 360 x pad / numLit, scaled by `led_brightness`; then `LedEngine` takes over with a full frame. Only the LED output is overridden: engine and UI run underneath. Config `boot_animation: false` turns it off. On the prototype its worst frame is 95 mA by the driver's own estimate at `led_brightness` 1 (37 mA at 0.5), far under the 350 mA cap. `HardwareInfo::numLitPads` (from the board description) tells the core which pads have a light.
- **Pads as buttons.** Actions: `bank_select n`, `bank_next/prev`, `note`, `cc` (momentary or toggle), `none`.
- **Groups.** JSON describes groups of controls with sequential numbering; the loader expands them to one binding per control.
- **UI.** The encoder and displays run a small page system: turn = next/previous page or adjust, press = enter/confirm. Pages, in browsing order: bank names, knob levels, pedal calibration, settings, about. Display 0 shows the page, display 1 is free for a second view. Only encoder 0 and displays 0-1 are used: on a board with more (Large B3: 5 encoders, 4 displays) the other encoders are not read by the UI and the other displays stay blank. Encoders cannot be bound to MIDI in `config.json`.
- **Device settings.** A few top-level config values can be changed on the device's Settings page and are kept in `/settings.json` (`lib/core/src/settings.*`, page in `ui_pages.*`; user view in CONFIG.md, "Settings on the device"). `config.json` gives the defaults; a value changed on the device is an override, written to the file and applied after `config.json` at start-up (after `/cal.json`), so it survives a new config. Only overrides are written; a value set back to config's removes its override; Reset to config removes the file (`Hal::removeFile`). The file's keys are the `config.json` key names, unknown keys are ignored. The settings are one table, `kSettingTable` in `settings.cpp`: id (the config key), label (at most 12 characters), kind (`Bool`, `Choice` for a stepped value with optional names, or `Action`), a function that reads config's value from `Config` and one that applies a value (to the live `Config`, and through `EngineView` if the engine must know). Adding a setting is one table entry plus those two functions; the page lists the table in order and scrolls when it is longer than the screen. `App` owns the `Config` and the `Settings`; `Config` always holds the values in force. The global pickup switch (`pickup_enabled`) lives in the engine (`Engine::setPickupEnabled`): when off every control behaves as in jump mode, the groups' own modes are untouched; switching it re-evaluates pickup as a bank change does, and a control it releases sends nothing until it moves again.
- **MIDI in.** CC/note matching a binding's address updates the stored value / pad state.
- **Names from Live.** The host may send names over SysEx (`LIVE_SYSEX.md`): per bank a title, group (row) names, each control's and pad's name and each control's value text. `LiveLink` (`lib/core/src/live_link.*`) takes them from `Hal::midiReceiveSysEx` into a fixed-size `LabelStore` allocated at start-up, and says HELLO through `Hal::midiSendSysEx` so the host sends everything after a reboot. Display 1's second view shows them (`ui_live.*`) when the current bank has any; otherwise it is unchanged. Config `live_labels: false` turns it all off. Board drivers reassemble SysEx with the header-only `lib/core/src/sysex.h`; the byte layouts are in `live_protocol.h` only.

## Config delivery

`/config.json` on the board's flash filesystem. If it is missing or invalid the firmware uses a built-in default and shows the error on the display. How the file gets there is up to the board driver (the prototype uses serial file transfer, `tools/density_config.py`); the core only needs `Hal::readFile`.

## Timing

Main loop target 1 kHz or better for analog scan and LED/engine update; buttons and the encoder are sampled at 2 kHz or faster (driver's job, e.g. timer or second core). Display refresh is slow (I2C) and must not stall the scan: draw at most one display per loop pass, at about 20-30 Hz.
