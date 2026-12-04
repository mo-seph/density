# Names from Live: the SysEx protocol

The Live script (ImproControl's `IC_Density`) tells the controller what its controls are called, so display 2 can show which device each row of knobs is on, and the name and value of the knob being turned. This file is the protocol; the byte layouts are in code in exactly one place on each side:

- firmware: `lib/core/src/live_protocol.h` (header-only; also used by the browser simulator)
- Live script: `_ImproControl/labels.py` in ImproControl

Both sides' tests encode and decode the same examples, `test/live_sysex_examples.json` (firmware: `test/test_live`, `../web/test/sysex.test.mjs`; ImproControl: `tests/test_labels.py`). Change the protocol there first.

## Messages

Every message is one complete System Exclusive message, small, and means the same however often it arrives (it sets something; it never adds to something). A receiver keeps no state between messages, so any message can be lost, repeated or reordered with respect to others without harm beyond that one item being stale until it is sent again.

```
F0 7D 44 6E <version> <command> <fields> F7
```

- `7D` is the MIDI manufacturer id for non-commercial and educational use; `44 6E` ("Dn") is this protocol's signature, so other 7D SysEx is ignored.
- `version` is `01`. A receiver ignores any message with a version it does not know.
- Fields are single data bytes (0-127). Text is 7-bit ASCII 20-7E (other bytes are shown as `?`), runs to the F7, and is at most 16 characters: the controller keeps the first 16 of a longer one. The sender shortens names to fit the screen (the HELLO says how many characters fit; see below).
- Counting is from 0 everywhere: bank 0 is the first bank.

| Command | Direction | Fields | Meaning |
|---|---|---|---|
| `01` LABEL | Live → controller | `bank kind index group text...` | Names one thing. `kind`: `00` the bank's title (`index` 0), `01` a group (a row of knobs: one device or track), `02` an analog control (`index` = AnalogId: knobs, then faders, then pedals, as config.json counts them, from 0), `03` a pad (`index` = PadId). `group`: for a control or pad, the group it belongs to; `7F` for none (and for kinds 0 and 1). Empty text removes that name. |
| `02` VALUE | Live → controller | `bank control text...` | The control's value as Live displays it (`-12.0 dB`, `1/8`, `On`). Empty text removes it. |
| `03` CLEAR | Live → controller | none | Forget every name and value. The script sends it when it starts (before sending everything) and when it stops. |
| `10` HELLO | controller → Live | `name_chars` | "I have just started (or loaded a config): send me everything." `name_chars` is how many characters fit a name in large text (10 on the prototype's 128-pixel displays). |

Anything else (another manufacturer, another signature, another version, an unknown command, fields missing or out of range) is ignored. The longest message is 27 bytes; the controller drops any SysEx over 64 bytes (`kMaxSysEx`) and any cut short.

The addressing is general: any bank (0-127), any analog control or pad by its id, any group, so Density Large B3 (43 controls, 115 pads) can use it unchanged. The prototype keeps groups 0-7 per bank and shows groups 0-3.

### Examples

| What | Bytes |
|---|---|
| bank 1's title is "FX" | `F0 7D 44 6E 01 01 00 00 00 7F 46 58 F7` |
| bank 1, group 2 is "Echo" | `F0 7D 44 6E 01 01 00 01 01 7F 45 63 68 6F F7` |
| bank 1, knob 6 (AnalogId 5) is "Feedback", in group 2 | `F0 7D 44 6E 01 01 00 02 05 01 46 65 65 64 62 61 63 6B F7` |
| bank 1, knob 6 shows "-12.0 dB" | `F0 7D 44 6E 01 02 00 05 2D 31 32 2E 30 20 64 42 F7` |
| forget everything | `F0 7D 44 6E 01 03 F7` |
| hello, 10 characters | `F0 7D 44 6E 01 10 0A F7` |

More, and messages that must be ignored, in `test/live_sysex_examples.json`.

## When things are sent

**Controller.** HELLO on the first loop pass after start-up (that is, once the config is loaded), then 1, 3, 7 and 15 s after the previous one, until any message of this protocol arrives; while USB is not connected it waits (retrying every 100 ms) without counting. Nothing else. With `"live_labels": false` in config.json it sends nothing and ignores what arrives.

**Live script.** When it starts: CLEAR, then everything. On HELLO: everything (at the length HELLO asks for). Then only what changes: it looks at every name every 0.25 s and every value text every 0.1 s, the way it already keeps the LEDs and knob values current, and queues the differences. At most 24 messages go out per 50 ms tick, the bank the controller is on first; while a message waits, a newer text for the same thing replaces it. So a full send (about 240 messages, 4 KB) takes about half a second, a turning knob sends at most 10 value texts a second, and the last value always arrives once it stops. When it stops (Live closes, the control surface is changed): CLEAR.

## What the controller does with them

Names and values are kept per bank (`lib/core/src/labels.h`, sized at start-up from the board and config: 4.7 kB for the prototype's 4 banks). Display 2 shows them when the bank on show has any name; otherwise it shows what it always did. See `LIVE.md` for what the screens show.

## Checking it by hand

In the simulator (`../web/`), the panel **Names, as if from Live** sends any of these messages to the simulated device, and the MIDI panel decodes every SysEx in and out. With **Mirror to Web MIDI ports**, SysEx passes both ways between the simulator and Live (the browser asks for SysEx permission).
