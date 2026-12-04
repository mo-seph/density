// Following a real board: every CC or note the board sends (read from its USB MIDI port by
// midi.js in 'follow' mode) moves or presses the matching control of the simulated device,
// so the simulated device, running the same config, ends up in the board's state and its
// displays and LEDs on screen track the real ones.
//
// Which control a message belongs to is decided by the firmware core (Firmware.follow ->
// dm_follow in wasm/density_web.cpp), from the simulated device's own config and state.
// This file only carries out the answer. No DOM: the simulator passes a "surface" that moves
// its on-screen controls, and the node test (test/follow.test.mjs) passes one that drives
// the core directly.
//
// surface = {
//   moveAnalog(id, raw)   // put analog control `id` where it reads `raw` (0-4095)
//   padDown(id, down)     // hold or let go of pad `id`
//   tapPad(id)            // press and release pad `id` (held long enough for the core to see it)
// }
//
// What cannot be followed (the board does not say it over MIDI, or not unambiguously):
export const FOLLOW_LIMITS = [
    'The encoder and the display pages: the encoder sends no MIDI.',
    'Bank changes made with bank pads that have no "send", or on the board\'s pages: the simulator only catches up when a control sends an address that belongs to one bank only.',
    'A control whose address is the same in every bank without being "shared" (bank_offset 0): it is applied in the bank the simulator is in, which may not be the board\'s.',
    'Two controls or pads with the same address in the same bank (the editor warns about these): ambiguous, skipped.',
    'Pads with action "none" or "send": none, and controls with "send": none: they send nothing.',
    'A control turned while waiting for pickup sends nothing, so the simulator does not see it move until it is picked up; knobs nobody has touched stay where the simulator has them.',
    'MIDI the computer sends to the board (DAW feedback) is not seen: it does not come out of the board\'s port.',
    'Blink and pulse effects run on each device\'s own clock, so they are not in step.',
];

const addrKey = (m) => `${m.type}/${m.channel}/${m.number}`;

export class BoardFollower {
    constructor(fw, surface) {
        this.fw = fw;
        this.surface = surface;
        this.held = new Map();   // address -> pad id, for momentary pads pressed by following
        this.count = 0;
        this.followed = 0;
    }

    // After the simulated device restarts: nothing is held any more.
    reset() { this.held.clear(); }

    // Carry out one message from the board. Returns what happened, for the MIDI monitor:
    //   { ok, name, op, bankSwitched: bank (0-based) or null, why }
    handle(m) {
        this.count++;
        // A momentary pad pressed by following is released by the next message on the
        // address it was pressed on, even if the bank has changed since (the board sends the
        // off on the address of the bank where it was pressed).
        const key = addrKey(m);
        if (this.held.has(key)) {
            const id = this.held.get(key);
            this.held.delete(key);
            this.surface.padDown(id, false);
            this.followed++;
            return { ok: true, name: `pad${id + 1}`, op: 'release', bankSwitched: null, why: '' };
        }

        let r = this.fw.follow(m);
        let bankSwitched = null;
        if (r.ok && r.switchBank) {
            // Only that bank has this address: the board is in it.
            this.fw.setBank(r.bank);
            bankSwitched = r.bank;
            r = this.fw.follow(m);
            if (!r.ok || r.switchBank) return { ok: false, name: r.name || '', op: 'none', bankSwitched, why: r.why || 'bank switch did not settle' };
        }
        if (!r.ok) return { ok: false, name: '', op: 'none', bankSwitched, why: r.why };

        if (r.kind === 'analog') {
            this.surface.moveAnalog(r.id, r.raw);
            this.followed++;
            return { ok: true, name: r.name, op: 'move', bankSwitched, why: '' };
        }
        switch (r.op) {
            case 'press':
                this.surface.padDown(r.id, true);
                this.held.set(key, r.id);
                break;
            case 'release':
                this.surface.padDown(r.id, false);
                break;
            case 'tap':
                this.surface.tapPad(r.id);
                break;
            default:
                return { ok: true, name: r.name, op: 'none', bankSwitched, why: r.why };
        }
        this.followed++;
        return { ok: true, name: r.name, op: r.op, bankSwitched, why: '' };
    }
}
