// JavaScript face of the firmware core compiled to WebAssembly (web/wasm/density_web.cpp).
// Works in the browser and in node (web/test/smoke.mjs).
//
//   const fw = await loadFirmware();   // the prototype; loadFirmware({}, 'density_large_b3') for Large B3
//   fw.validate(text)            -> { ok, error, line, warnings }
//   fw.boot(text)                // power on with this /config.json (null: no file)
//   fw.setAnalog(2, 4055); fw.step(16);
//   fw.takeMidiOut()             -> [{ ms, type: 'cc'|'note', channel, number, value }]
import createDensity from '../wasm/density.js';

export const MIDI_CC = 1;
export const MIDI_NOTE = 2;

// "line 14: ..." or "opened on line 3" in a loader message -> 14 / 3; null if none.
export function errorLine(msg) {
    const m = /\bline (\d+)/.exec(msg || '');
    return m ? Number(m[1]) : null;
}

export const DEFAULT_BOARD = 'density_proto';

// board: id of the board to simulate (see fw.boards()); the default is the prototype.
export async function loadFirmware(moduleOptions = {}, board = DEFAULT_BOARD) {
    const M = await createDensity(moduleOptions);
    const fw = new Firmware(M);
    if (board && board !== fw.hw.id && !fw.setBoard(board)) throw new Error(`unknown board '${board}'`);
    return fw;
}

export class Firmware {
    constructor(M) {
        this.M = M;
        const f = (name, ret, args) => M.cwrap(name, ret, args);
        // String arguments go through malloc (cwrap's 'string' uses the small C stack).
        this._validate = f('dm_validate', 'number', ['number']);
        this._fileWrite = f('dm_file_write', null, ['number', 'number']);
        this._fileExists = f('dm_file_exists', 'number', ['number']);
        this._fileRead = f('dm_file_read', 'number', ['number']);
        this._fileRemove = f('dm_file_remove', null, ['number']);
        this._fileList = f('dm_file_list', 'number', []);
        this._boot = f('dm_boot', null, []);
        this._step = f('dm_step', null, ['number', 'number']);
        this._millis = f('dm_millis', 'number', []);
        this._setAnalog = f('dm_set_analog', null, ['number', 'number']);
        this._getAnalog = f('dm_get_analog', 'number', ['number']);
        this._setPad = f('dm_set_pad', null, ['number', 'number']);
        this._encTurn = f('dm_encoder_turn', null, ['number', 'number']);
        this._encPress = f('dm_set_encoder_pressed', null, ['number', 'number']);
        this._midiIn = f('dm_midi_in', null, ['number', 'number', 'number', 'number']);
        this._midiCount = f('dm_midi_out_count', 'number', []);
        this._midiPtr = f('dm_midi_out_ptr', 'number', []);
        this._midiClear = f('dm_midi_out_clear', null, []);
        this._ledsPtr = f('dm_leds_ptr', 'number', []);
        this._ledShows = f('dm_led_shows', 'number', []);
        this._fbPtr = f('dm_fb_ptr', 'number', ['number']);
        this._fbFlushes = f('dm_fb_flushes', 'number', ['number']);
        this._logTake = f('dm_log_take', 'number', []);
        this._message = f('dm_message', 'number', []);
        this._warnings = f('dm_warnings', 'number', []);
        this._state = f('dm_state', 'number', []);
        this._hwInfo = f('dm_hw_info', 'number', []);
        this._setBoard = f('dm_set_board', 'number', ['number']);
        this._boards = f('dm_boards', 'number', []);
        this._follow = f('dm_follow', 'number', ['number', 'number', 'number', 'number']);
        this._setBank = f('dm_set_bank', 'number', ['number']);
        this._sysexIn = f('dm_sysex_in', null, ['number', 'number']);
        this._sysexOutTake = f('dm_sysex_out_take', 'number', []);
        this._sysexDescribe = f('dm_sysex_describe', 'number', ['number', 'number']);
        this._testLabel = f('dm_test_label', 'number', ['number', 'number', 'number', 'number', 'number']);
        this._testValue = f('dm_test_value', 'number', ['number', 'number', 'number']);
        this._testClear = f('dm_test_clear', 'number', []);
        this._live = f('dm_live', 'number', []);
        this.hw = JSON.parse(this._str(this._hwInfo()));
        this.booted = false;
    }

    // ---- which board: before boot. Clears the simulated flash. Returns false for an unknown id.
    setBoard(id) {
        const ok = this._withStrings([id], (p) => this._setBoard(p)) === 1;
        this.hw = JSON.parse(this._str(this._hwInfo()));
        this.booted = false;
        return ok;
    }
    // [{ id, title }] for every board this build knows.
    boards() { return JSON.parse(this._str(this._boards())); }

    _str(ptr) { return ptr ? this.M.UTF8ToString(ptr) : ''; }

    // Call fn with each string argument as a malloc'd C string.
    _withStrings(strs, fn) {
        const M = this.M;
        const ptrs = strs.map((s) => {
            if (s === null || s === undefined) return 0;
            const n = M.lengthBytesUTF8(s) + 1;
            const p = M._malloc(n);
            M.stringToUTF8(s, p, n);
            return p;
        });
        try { return fn(...ptrs); } finally { ptrs.forEach((p) => p && M._free(p)); }
    }

    // ---- config validation: the firmware's own loadConfig + configWarnings ----
    validate(text) {
        const r = JSON.parse(this._str(this._withStrings([text], (p) => this._validate(p))));
        r.line = r.ok ? null : errorLine(r.error);
        return r;
    }

    // ---- simulated flash ----
    writeFile(path, data) { this._withStrings([path, data], (p, d) => this._fileWrite(p, d)); }
    readFile(path) {
        return this._withStrings([path], (p) => (this._fileExists(p) ? this._str(this._fileRead(p)) : null));
    }
    removeFile(path) { this._withStrings([path], (p) => this._fileRemove(p)); }
    listFiles() { return this._str(this._fileList()).split('\n').filter(Boolean); }

    // ---- power ----
    // Boot with `config` as /config.json; null removes the file; undefined keeps what is there.
    boot(config) {
        if (config === null) this.removeFile('/config.json');
        else if (config !== undefined) this.writeFile('/config.json', config);
        this._boot();
        this.booted = true;
    }
    step(ms, loopsPerMs = 1) { if (this.booted && ms > 0) this._step(ms | 0, loopsPerMs | 0); }
    millis() { return this._millis() >>> 0; }

    // ---- inputs ----
    setAnalog(id, raw) { this._setAnalog(id, Math.round(raw)); }
    getAnalog(id) { return this._getAnalog(id); }
    setPad(id, down) { this._setPad(id, down ? 1 : 0); }
    turnEncoder(steps, enc = 0) { this._encTurn(enc, steps | 0); }
    setEncoderPressed(down, enc = 0) { this._encPress(enc, down ? 1 : 0); }
    midiIn(type, channel, number, value) {
        const t = type === 'cc' ? MIDI_CC : type === 'note' ? MIDI_NOTE : type;
        this._midiIn(t, channel, number, value);
    }

    // ---- outputs ----
    takeMidiOut() {
        const n = this._midiCount();
        if (!n) return [];
        const base = this._midiPtr();
        const H = this.M.HEAPU8;
        const out = [];
        for (let i = 0; i < n; ++i) {
            const o = base + i * 8;
            const ms = (H[o] | (H[o + 1] << 8) | (H[o + 2] << 16) | (H[o + 3] << 24)) >>> 0;
            const t = H[o + 4];
            out.push({ ms, type: t === MIDI_CC ? 'cc' : t === MIDI_NOTE ? 'note' : 'none',
                       channel: H[o + 5], number: H[o + 6], value: H[o + 7] });
        }
        this._midiClear();
        return out;
    }
    // Linear RGB per pad as the core set it: Uint8Array of numPads * 3 (a copy).
    leds() {
        const p = this._ledsPtr();
        return this.M.HEAPU8.slice(p, p + this.hw.pads * 3);
    }
    ledShows() { return this._ledShows() >>> 0; }
    // Display i as last flushed: Uint8Array(128 * 64) of 0/1 (a view; copy it to keep it).
    framebuffer(i) {
        const p = this._fbPtr(i);
        return this.M.HEAPU8.subarray(p, p + this.hw.displayWidth * this.hw.displayHeight);
    }
    flushes(i) { return this._fbFlushes(i) >>> 0; }
    takeLog() { return this._str(this._logTake()).split('\n').filter(Boolean); }

    // The last boot's result: '' if /config.json loaded, else what the device shows.
    message() { return this._str(this._message()); }
    warnings() { return JSON.parse(this._str(this._warnings()) || '[]'); }
    // { bank, name, banks:[{name,hue}], analog:[{pos,stored,picked,dir,moving}], pads:[0|1], page, editing, bootAnim }
    state() { return JSON.parse(this._str(this._state()) || 'null'); }

    // ---- following a real board (web/js/follow.js) ----
    // What a message the board sent means for this simulated device, decided by the core's
    // own tables (dm_follow in wasm/density_web.cpp):
    //   { ok, kind: 'analog'|'pad', id, name, bank, switchBank, raw } or { ..., op, why } or { ok: false, why }
    follow(m) {
        const t = m.type === 'cc' ? MIDI_CC : m.type === 'note' ? MIDI_NOTE : 0;
        return JSON.parse(this._str(this._follow(t, m.channel, m.number, m.value)));
    }
    // Set the current bank (0-based) as the board's UI would; returns the bank now current.
    setBank(b) { return this._setBank(b | 0); }

    // ---- SysEx: names from Live (LIVE_SYSEX.md) ----
    // Bytes from the host (array or Uint8Array; a whole message or any piece of a stream).
    sysexIn(bytes) {
        const n = bytes.length;
        if (!n) return;
        const p = this.M._malloc(n);
        try { this.M.HEAPU8.set(bytes, p); this._sysexIn(p, n); } finally { this.M._free(p); }
    }
    // SysEx the device sent since the last call: [[0xF0, ..., 0xF7], ...].
    takeSysExOut() { return JSON.parse(this._str(this._sysexOutTake()) || '[]'); }
    // What a SysEx means in the labels protocol, decoded by the firmware's own code:
    // { ours: false } | { ours: true, ok: false, why } | { ours: true, ok: true, command: 'label'|'value'|'clear'|'hello', ... }
    describeSysEx(bytes) {
        const n = bytes.length;
        const p = this.M._malloc(Math.max(1, n));
        try { this.M.HEAPU8.set(bytes, p); return JSON.parse(this._str(this._sysexDescribe(p, n))); } finally { this.M._free(p); }
    }
    // A test label typed on the page, as if Live had sent it. kind: 'title'|'group'|'control'|'pad'
    // (or 0-3); group: the group a control or pad is in (127 or undefined: none). Returns the
    // bytes sent, or null if out of range.
    testLabel(bank, kind, index, group, text) {
        const k = typeof kind === 'string' ? ['title', 'group', 'control', 'pad'].indexOf(kind) : kind;
        const g = group === undefined || group === null ? 127 : group;
        const r = this._withStrings([text || ''], (t) => this._str(this._testLabel(bank | 0, k, index | 0, g | 0, t)));
        return r ? JSON.parse(r) : null;
    }
    testValue(bank, control, text) {
        const r = this._withStrings([text || ''], (t) => this._str(this._testValue(bank | 0, control | 0, t)));
        return r ? JSON.parse(r) : null;
    }
    testClear() { return JSON.parse(this._str(this._testClear()) || '[]'); }
    // { enabled, heard, hellos, received, ignored, dropped, active, shown, bytes } or null before boot.
    live() { return JSON.parse(this._str(this._live()) || 'null'); }
}
