// Optional bridge between the simulator and real MIDI ports (Web MIDI API): either the
// simulated device drives a DAW and follows it (mirror), or the simulator follows a real
// board plugged in over USB (follow). Off until the user picks a mode. No DOM beyond the two
// <select>s it is given, so node tests can drive it with stand-ins.

export function toBytes(m) {
    const ch = (m.channel - 1) & 15;
    if (m.type === 'cc') return [0xb0 | ch, m.number & 127, m.value & 127];
    if (m.type === 'note') return m.value ? [0x90 | ch, m.number & 127, m.value & 127] : [0x80 | ch, m.number & 127, 0];
    return null;
}

// -> { type, channel, number, value } or null for anything the device does not take.
export function fromBytes(d) {
    if (!d || d.length < 3) return null;
    const st = d[0] & 0xf0, channel = (d[0] & 15) + 1;
    if (st === 0xb0) return { type: 'cc', channel, number: d[1], value: d[2] };
    if (st === 0x90) return { type: 'note', channel, number: d[1], value: d[2] };
    if (st === 0x80) return { type: 'note', channel, number: d[1], value: 0 };
    return null;
}

// The USB product name the firmware enumerates with (src/board/density_proto/proto_hal.cpp,
// kUsbName: USB.setProduct and MidiUSB.setName). How it shows up as a Web MIDI port name
// depends on the OS ("Density" on Windows and usually on macOS; macOS or Linux may add the
// jack or port name after it), so a port is picked when its name contains it.
export const BOARD_PORT_NAME = 'Density';
export const isBoardPortName = (name) => new RegExp(`\\b${BOARD_PORT_NAME}\\b`, 'i').test(name || '');

// Two modes, never both at once:
//   'mirror': the simulated device is the device. Its MIDI goes to the chosen output port;
//             messages arriving on the chosen input port go to it as if from the computer
//             (onMessage). SysEx too, both ways (onSysEx, sendSysEx: the names Live sends,
//             LIVE_SYSEX.md), when the browser grants SysEx access; it asks for it, and if the
//             answer is no, mirroring carries on without SysEx (this.sysex is false).
//   'follow': a real board is connected. The chosen input port is the board's own USB MIDI
//             port; everything the board sends goes to onBoardMessage, so the simulator can
//             follow it. Nothing is ever sent to any port (send() does nothing), so the
//             simulated device's own MIDI cannot loop back into the DAW or the board.
export class MidiBridge {
    constructor({ outSelect, inSelect, onMessage, onBoardMessage, onSysEx, onStatus, nav }) {
        this.outSelect = outSelect;
        this.inSelect = inSelect;
        this.onMessage = onMessage;
        this.onSysEx = onSysEx || (() => {});
        this.sysex = false;          // the browser granted SysEx: names from Live pass both ways
        this.sysexRefused = false;   // asked and refused (not asked again until reload)
        this.onBoardMessage = onBoardMessage || (() => {});
        this.onStatus = onStatus;
        this.nav = nav || (typeof navigator !== 'undefined' ? navigator : null);
        this.access = null;
        this.out = null;
        this.in = null;
        this.enabled = false;
        this.mode = 'mirror';
        this.userPickedIn = false;   // follow mode: do not override a port the user chose
        outSelect.addEventListener('change', () => this.pick());
        inSelect.addEventListener('change', () => { this.userPickedIn = true; this.pick(); });
    }

    static supported(nav = typeof navigator !== 'undefined' ? navigator : null) { return !!nav && 'requestMIDIAccess' in nav; }

    get following() { return this.enabled && this.mode === 'follow'; }

    // mode: 'mirror' or 'follow'.
    async enable(mode = 'mirror') {
        if (!MidiBridge.supported(this.nav)) { this.onStatus('This browser has no Web MIDI (use Chrome or Edge).'); return false; }
        // Mirroring passes SysEx (Live's names), which needs the browser's extra permission:
        // ask for it once; if refused, carry on without it. Following never needs it.
        const wantSysex = mode === 'mirror' && !this.sysex && !this.sysexRefused;
        if (wantSysex) {
            try {
                this.access = await this.nav.requestMIDIAccess({ sysex: true });
                this.sysex = true;
            } catch (e) {
                this.sysexRefused = true;
            }
        }
        try {
            this.access = this.access || await this.nav.requestMIDIAccess({ sysex: false });
        } catch (e) {
            this.onStatus('MIDI access was refused: ' + e.message);
            return false;
        }
        if (this.mode !== mode) this.userPickedIn = false;
        this.mode = mode;
        this.access.onstatechange = () => this.fill();
        this.enabled = true;
        this.fill();
        return true;
    }

    disable() {
        this.enabled = false;
        if (this.in) this.in.onmidimessage = null;
        this.in = this.out = null;
        this.onStatus('');
    }

    fill() {
        if (!this.access) return;
        const keep = (sel, ports) => {
            const cur = sel.value;
            sel.innerHTML = '';
            sel.append(new Option('(none)', ''));
            for (const p of ports.values()) sel.append(new Option(p.name, p.id));
            if ([...sel.options].some((o) => o.value === cur)) sel.value = cur;
        };
        keep(this.outSelect, this.access.outputs);
        keep(this.inSelect, this.access.inputs);
        if (this.mode === 'follow' && !this.userPickedIn && !this.inSelect.value) {
            for (const p of this.access.inputs.values()) {
                if (isBoardPortName(p.name)) { this.inSelect.value = p.id; break; }
            }
        }
        this.pick();
    }

    pick() {
        if (!this.enabled || !this.access) return;
        if (this.in) this.in.onmidimessage = null;
        this.in = this.access.inputs.get(this.inSelect.value) || null;
        if (this.mode === 'follow') {
            this.out = null;
            if (this.in) this.in.onmidimessage = (e) => { const m = fromBytes(e.data); if (m) this.onBoardMessage(m, e.data); };
            this.onStatus(this.in ? `Following ${this.in.name}. Nothing is sent to any MIDI port while following.`
                : this.access.inputs.size ? `Choose the board's port (its name contains "${BOARD_PORT_NAME}").`
                    : 'No MIDI input ports found. Is the board plugged in and running the firmware?');
            return;
        }
        this.out = this.access.outputs.get(this.outSelect.value) || null;
        if (this.in) {
            this.in.onmidimessage = (e) => {
                if (e.data && e.data[0] === 0xf0) { if (this.sysex) this.onSysEx(e.data); return; }
                const m = fromBytes(e.data);
                if (m) this.onMessage(m);
            };
        }
        const n = this.access.outputs.size + this.access.inputs.size;
        const sx = this.sysex ? ' SysEx on: names from Live reach the displays.'
            : ' SysEx refused by the browser: no names from Live (everything else works; allow MIDI SysEx for this page in the site settings and reload to have them).';
        this.onStatus(n ? `${this.out ? 'Sending to ' + this.out.name : 'No output chosen'}; ${this.in ? 'listening to ' + this.in.name : 'no input chosen'}.${sx}`
                        : 'No MIDI ports found. On a Mac, enable the IAC Driver in Audio MIDI Setup to get a virtual port.');
    }

    // The simulated device's MIDI to the real output port: only when mirroring.
    send(m) {
        if (!this.enabled || this.mode !== 'mirror' || !this.out) return;
        const b = toBytes(m);
        if (b) try { this.out.send(b); } catch (e) { /* port went away */ }
    }

    // A whole SysEx message (F0 ... F7) from the simulated device: only when mirroring with
    // SysEx granted. Returns true if it was sent.
    sendSysEx(bytes) {
        if (!this.enabled || this.mode !== 'mirror' || !this.out || !this.sysex) return false;
        try { this.out.send(bytes); return true; } catch (e) { return false; }
    }
}
