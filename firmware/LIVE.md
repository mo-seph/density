# Density with Ableton Live

`../hardware/density-proto/board/config.live.json` sets the controller up for the `IC_Density` remote script in ImproControl (a separate project of Ableton Live remote scripts, not part of this repository). The two files must agree; ImproControl's tests check that they do (`tests/test_density.py`).

Live sends every parameter back to the controller on the knob's own CC, so each knob's stored value follows Live and the knob waits to be picked up: it sends nothing until you turn it to the value Live has. The config sets `"pickup_indicator": false`, so the pad does not blink red/blue meanwhile (set it to `true` to have that back). It also sends the state of every pad's switch (a device parameter, a send, a mute) back as a note, which lights the pad: the pads are momentary on the controller, Live decides what a press means, so a lit pad always shows what is really on in Live.

## Trying it today, without the hardware

The browser simulator runs the real firmware and can talk to Live through the Mac's virtual MIDI ports.

1. **Make two virtual ports.** Open Audio MIDI Setup, then Window > Show MIDI Studio. Double-click **IAC Driver**, tick **Device is online**, and make two buses (the + button), named for example `Density to Live` and `Live to Density`.

   Why two and not one: an IAC bus hands everything sent to it to everyone listening on it, the sender included. With one bus, Live would hear its own lights as pad presses (and press them again, and again), and the simulator would hear its own knobs.

2. **Serve the simulator** and open it in Chrome or Edge:
   ```sh
   cd web            # from the repository root
   python3 -m http.server 8000
   ```
   then <http://localhost:8000/>.

3. **Load the config.** On the Editor tab, Open file... and choose `hardware/density-proto/board/config.live.json`. On the Simulator tab, press **Apply config**. The display should say `Density Live`.

4. **Connect it.** Still on the Simulator tab, tick **Mirror to Web MIDI ports** (allow MIDI access, including SysEx, when the browser asks: SysEx carries the names for the screens; refuse it and everything else still works, without names). Set **Out** to `Density to Live` and **In** to `Live to Density`.

5. **Install the script** (once): in the ImproControl folder run `sh install.sh`, then **restart Live** (it only looks for control surfaces when it starts).

6. **In Live**, Settings > Link, Tempo & MIDI: choose `IC_Density` (it may show as `IC Density`) as a Control Surface, with **Input** `Density to Live` and **Output** `Live to Density`.

   In the MIDI Ports list below, leave **Track** and **Remote** off for both of those ports. Remote on the input would let a MIDI-mapped control answer the knobs too; Track would send the pad notes to the armed track; and with Remote or Track on the output, Live's own MIDI-map feedback and clip MIDI would also reach the controller and fight the script over the lights and stored values.

Turn a knob in the simulator: the parameter moves in Live, and the MIDI panel shows the value coming back. Change the parameter with the mouse in Live: the knob's stored value moves, and the knob does nothing until you turn it to that value (its pad keeps showing only what Live lights).

With the real board the steps are the same from step 5, except that Live's Input and Output are both the board's own USB MIDI port (no IAC needed, and one port is fine: a USB device does not hear what it sends). Upload `config.live.json` from the Device tab first.

## What each control does

Knobs are numbered across the rows, 1-4 being the top row; the pad under knob *n* is pad *n*. **A row is one track or device**, and the four knobs across it are its parameters (or sends) 1-4, left to right; the pad under each knob belongs to the same row. (The FX3 is the other way round; `LAYOUT` in `IC_Density/config.py` turns the script to columns in one place, and this file would then need its table turned too.) Everything is on MIDI channel 1, both ways.

| Control | Bank | In Live | MIDI | Comes back from Live |
|---|---|---|---|---|
| Knobs, row 1-4 | 1 FX | returns A-D: device parameters 1-4 (column 1-4) | CC 16-31 | the parameter's value |
| Pads, tap | 1 FX | that return's device parameters 5-8 on/off (column 1-4) | note 36-51 | lit when on |
| Pads, hold | 1 FX | column 1: mute the return; 2: select it in Live; 3: clear its gesture loop; 4: record a gesture loop (hold again: play it) | | column 3 winks while the loop plays, column 4 flashes while it records |
| Knobs | 2 Master | master devices 1-4 (rows): parameters 1-4 (columns) | CC 32-47 | the parameter's value |
| Pads | 2 Master | parameters 5-8 of that master device on/off | note 52-67 | lit when on |
| Knobs | 3 Sends | returns A-D (rows): their sends to returns A-D (columns) | CC 48-63 | the send's value |
| Pads | 3 Sends | the send above it off (to zero, remembering its level) / back on to that level | note 68-83 | lit while the send is above zero |
| Pads, hold | 3 Sends | column 3: clear the gesture loop of that return's sends; column 4: record one (hold again: play it) | | as in bank 1 |
| Knobs | 4 Mix | volume: row 1 tracks 1-4, row 2 tracks 5-8, row 3 tracks 9-12, row 4 returns A-D | CC 64-79 | the volume |
| Pads | 4 Mix | mute that track or return | note 84-99 | lit when muted |
| Fader | every bank | master volume | CC 7 | the volume (waits for pickup) |
| Pedal 1, 2 | every bank | volume of return A, B | CC 11, 12 | the volume (the pedal jumps, no pickup) |
| Pads 17-20 | | choose bank 1-4 on the controller; Live notes which bank is up (shown in the display device). Pad 18 (Master) also selects the master track in Live, as the FX3's page 4 button does | note 100-103 | (the controller lights them itself) |
| Encoder, screens | | the controller's own menus; nothing is sent to Live | | |

Knob *n* (1-16) in bank *b* (1-4) sends CC `16 + 16(b-1) + (n-1)`; its pad sends note `36 + 16(b-1) + (n-1)`.

**Tap and hold.** The pads are plain momentary buttons on the controller (note on when pressed, note off when let go); the script times them. Where a pad has a hold (all of bank 1, columns 3-4 of bank 3), a press shorter than 0.4 s is a tap and a longer one a hold, and **both act when you let go**. Pads with no hold (bank 2, bank 4, columns 1-2 of bank 3) act as soon as they are pressed.

**Loop lights.** The two loop pads of a row still show their own on/off state, with the loop on top: the column 4 pad flashes quickly while its loop records, or waits for the next bar to start when loops are quantised; the column 3 pad winks (its light flips for 0.2 s once a second: a lit pad blinks off, a dark one blinks on) while its loop plays. While a loop plays it owns its group, as on the FX3: the knobs and on/off taps of that row do nothing until the loop is cleared. For bank 3 that group is the return's whole mixer, so a playing send loop on a return also holds that return's volume (its knob in bank 4 row 4, and pedal 1 or 2 for returns A and B) until it is cleared.

A Sends pad remembers the level per return and send, not per pad, so it survives a bank change. Switched on with no level remembered (the send was already at zero the first time), it goes back to the knob's last level, or to 0 dB (the send's top) if the knob has not been turned.

A return's send to itself (bank 3, knobs and pads 1, 6, 11 and 16) is bound like the others, but Live keeps that send disabled: turning the knob or pressing the pad changes nothing, and the pad stays dark.

While a send is off, Live sends 0 on its knob's CC, so unless the knob is already at the bottom it waits to be picked up: turning it does nothing until it reaches the bottom. The pad is simply dark (no blinking: the pickup indicator is off in this config). Switched back on, the knob's old level comes back, the knob (if not moved) is picked up again and the pad is lit steadily in the bank colour.

## Names on the screens

The script tells the controller what its knobs are, over SysEx (protocol: [`LIVE_SYSEX.md`](LIVE_SYSEX.md)): each bank's title, each row's device or track, each knob's parameter and the value as Live writes it (`-12.0 dB`, `35 %`, `1/8`). It keeps them current: add, remove, move or rename a device, rename a track or return, and the names change within a second. Names are shortened to fit (10 characters on the prototype: `Glue Compressor` becomes `Gl Cmprssr`), and letters Live writes outside plain ASCII are made readable (`é` → `e`, `µ` → `u`, `→` dropped).

**Display 1** is unchanged: the levels.

**Display 2**, in a bank the script has named (all four with this config):

| When | Shows |
|---|---|
| Nothing being turned | The bank title, dark on a light bar across the top, then the four rows' names in large letters, top row first (FX: the four returns' first devices, `Reverb`, `Echo`, ...; Master: the master track's devices; Sends: `to A Reverb` ...: the return each column sends to, rows being the returns; Mix: `Tracks 1-4`, `Tracks 5-8`, `Tracks 9-12`, `Returns`). A row with no device shows `-`. |
| A knob, the fader or a pedal is turned | Top line: its row's name and its value 0-127. Large: the parameter's name (`Feedback`), and under it the value as Live shows it (`35 %`). At the bottom the 0-127 bar (hollow with a tick at Live's value while the knob waits to be picked up). Stays until 1.5 s after it stops, then back to the names. |
| Before Live has sent any names (Live not running, script not chosen, SysEx refused in the simulator), in a bank without names, or with `"live_labels": false` in the config | Exactly as without Live: the bank name and the knob being turned (`Knob 16 / 47`). |

```
 FX█████████████████████████       Echo                 81
 Reverb                             Feedback
 Echo                               35 %
 Gl Cmprssr
 Hybrd Rvrb                         [███████████░░░░░░░░░]
   idle                               knob 6 turned
```

**Start-up.** When the controller starts (or loads a config) it says hello, so the script sends everything again: after replugging the board or restarting the simulator, the names are back within about a second if Live is running. It asks again after 1, 3, 7 and 15 s until the script answers. When Live starts or the script is chosen, the script sends everything without being asked. When Live closes, it clears the names, and the screen goes back to how it is without Live.

**Checking it at the desk** (each a minute or less):

- *Names arrive.* Choose `IC_Density` in Live with the board connected: display 2 shows `FX` and the four returns' first devices. If not, send `@INFO` on the board's serial console: `@SYSEX in=0` means nothing arrived (check the control surface's Output is the board); `in=` counting but no names, check `"live_labels"` is not `false`.
- *Hello works.* Unplug the board and plug it back in with Live running: the names come back within a few seconds without touching Live.
- *Names follow Live.* Rename a device on return B (or swap it for another): row 2's name changes within a second.
- *Values.* Turn knob 6: display 2 shows its parameter's name and Live's value text, which keeps up while it turns and settles on Live's final value.
- *No trouble.* Live's `Log.txt` has no `send_midi failed` and no Python error from `IC_Density`.

## Changing the mapping

Change `IC_Density/config.py` and `../hardware/density-proto/board/config.live.json` together, then run ImproControl's tests (`python3.11 -m unittest discover -s tests`); the Density tests read this file (or the one named by `DENSITY_CONFIG`) and fail if the two disagree.
