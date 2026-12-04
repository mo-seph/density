// The Simulator tab: a drawing of the selected board driven by the real firmware core
// (WebAssembly). Inputs go to the simulated Hal; LEDs, displays and MIDI are read back from it
// every animation frame. The drawing comes from a layout file (web/boards/*.json): positions in
// mm from the board's top left corner, one entry per control, numbered as config.json numbers
// them. proto.json is the 125 x 130 prototype (from its top render; the microcontroller module
// is left out and the displays use its room); large_b3.json is generated from the Large B3 KiCad
// board (in development, not manufactured). The drawing is flat and diagrammatic.
//
// Control ids: knob n is AnalogId n-1; fader n is numKnobs + n-1; pedal n follows the faders;
// pad n is PadId n-1; encoder n is encoder n-1; display n is display n-1.
import { MidiBridge } from './midi.js';
import { BoardFollower, FOLLOW_LIMITS } from './follow.js';
import { hueCss } from './editor.js';

const $ = (id) => document.getElementById(id);
const RAW_MIN = 40, RAW_MAX = 4055;   // the buffered pots never reach the rails (docs/electrical.md)
const PROTO_W = 125;                  // the CSS sizes (cqw) were written for this board width

const MIN_PRESS_MS = 40;
const clamp01 = (v) => Math.min(1, Math.max(0, v));

function div(cls, parent, html) {
    const e = document.createElement('div');
    e.className = cls;
    if (html) e.innerHTML = html;
    parent.append(e);
    return e;
}

// Monitor-friendly LED colour. The core's values are linear and the board's driver applies
// gamma 2.2 to the PWM; a lit LED in a room still shows its dimmest levels, a dark-themed
// screen would not. Lift the low end so a 4 % floor is still visible.
function ledCss(r, g, b) {
    const f = (c) => Math.round(255 * Math.pow(c / 255, 0.45));
    return `rgb(${f(r)},${f(g)},${f(b)})`;
}

// The toolbar's one-line form of a message the device sent: "ch1 CC 18 = 54".
function shortMidi(m) {
    if (m.type === 'cc') return `ch${m.channel} CC ${m.number} = ${m.value}`;
    return `ch${m.channel} Note ${m.number} ${m.value ? 'on ' + m.value : 'off'}`;
}

// What a control is called in a tooltip: "Knob 13 (knob13: return 1 block row 1)". The
// prototype's layout has no roles, so its tooltips stay "Knob 3".
function nameOf(kind, c) {
    const Kind = kind[0].toUpperCase() + kind.slice(1);
    return c.role ? `${Kind} ${c.n} (${kind}${c.n}: ${c.role})` : `${Kind} ${c.n}`;
}

export class Simulator {
    // layout: the board's layout file (web/boards/*.json), already parsed.
    constructor(app, layout) {
        this.app = app;
        this.fw = app.fw;
        this.L = layout;
        this.W = layout.width;
        this.H = layout.height;
        const hw = this.fw.hw;
        const want = { knobs: hw.knobs, faders: hw.faders, pedals: hw.pedals, pads: hw.pads, encoders: hw.encoders, displays: hw.displays };
        for (const [k, n] of Object.entries(want)) {
            if (layout[k].length !== n) throw new Error(`layout ${layout.board}: ${layout[k].length} ${k}, the firmware has ${n}`);
        }
        this.nK = hw.knobs;
        this.nF = hw.faders;
        this.visible = false;
        this.knobPos = new Array(hw.knobs).fill(0);
        this.faderPos = new Array(hw.faders).fill(0);
        this.pedal = layout.pedals.map(() => ({ pos: 0, plugged: false }));
        this.pads = layout.pads.map(() => ({ down: false, latched: false }));
        this.encs = layout.encoders.map(() => ({ angle: 0, down: false, since: undefined, releasePending: false }));
        this.lastFlush = layout.displays.map(() => -1);
        this.lastT = null;
        this.frac = 0;
        this.state = null;
        this.midiRows = 0;

        this.build();
        this.wire();
        this.midi = new MidiBridge({
            outSelect: $('webmidi-out'), inSelect: $('webmidi-in'),
            onMessage: (m) => this.hostSend(m, 'midi port'),
            onBoardMessage: (m) => this.boardMessage(m),
            onSysEx: (bytes) => this.hostSysEx(bytes, 'midi port'),
            onStatus: (s) => { $('webmidi-note').textContent = s; },
        });
        // Following a real board: the core decides what each message means (follow.js).
        this.follower = new BoardFollower(this.fw, {
            moveAnalog: (id, raw) => this.moveAnalogTo(id, raw),
            padDown: (id, down) => { const st = this.pads[id]; st.latched = false; st.down = down; this.pushPad(id); },
            tapPad: (id) => { const st = this.pads[id]; st.latched = false; st.down = true; this.pushPad(id); st.down = false; this.pushPad(id); },
        });
        const lim = $('follow-limits-list');
        lim.innerHTML = '';
        for (const t of FOLLOW_LIMITS) { const li = document.createElement('li'); li.textContent = t; lim.append(li); }
        if (!MidiBridge.supported()) {
            $('webmidi-mode').disabled = true;
            $('webmidi-note').textContent = 'This browser has no Web MIDI, so the simulator cannot use real MIDI ports or follow a board (use Chrome or Edge). Everything else works.';
        }
        requestAnimationFrame((t) => this.frame(t));
    }

    setVisible(v) {
        this.visible = v;
        if (v) { this.lastFlush.fill(-1); this.board.focus({ preventScroll: true }); }
    }

    pct(v, of) { return `${(v / of) * 100}%`; }
    place(e, x, y) {
        e.style.left = this.pct(x, this.W);
        e.style.top = this.pct(y, this.H);
        return e;
    }
    // A rectangle {x, y, w, h} in mm.
    box(e, r) {
        this.place(e, r.x, r.y);
        e.style.width = this.pct(r.w, this.W);
        e.style.height = this.pct(r.h, this.H);
        return e;
    }

    // ---------------------------------------------------------------- drawing the board
    build() {
        const L = this.L;
        const b = this.board = $('board');
        b.tabIndex = 0;
        b.innerHTML = '';
        b.style.aspectRatio = `${this.W} / ${this.H}`;
        b.style.setProperty('--k', String(PROTO_W / this.W));
        b.style.borderRadius = `${(L.cornerRadius / this.W) * 100}cqw`;
        b.classList.toggle('dense', this.W > 200);
        b.dataset.board = L.board;

        for (const h of L.holes || []) {
            const e = this.place(div('hole', b), h.x, h.y);
            e.style.width = this.pct(h.d, this.W);
        }

        // displays
        this.oled = [];
        const bigBox = $('big-displays');
        bigBox.innerHTML = '';
        bigBox.classList.toggle('many', L.displays.length > 2);
        for (const d of L.displays) {
            const c = document.createElement('canvas');
            c.width = 128; c.height = 64; c.className = 'oled';
            c.title = `Display ${d.n}${d.role && d.rotate ? ` (${d.ref}): mounted turned, the picture reads ${d.rotate < 0 ? 'bottom to top' : 'top to bottom'}` : ''}`;
            if (d.cell) {
                // the prototype: canvas and label in a cell, at a whole-number scale (sizeOleds)
                const cell = this.box(div('oled-cell', b), d.cell);
                cell.append(c);
                div('oled-label', cell, d.label.text);
            } else {
                // drawn where the module is, in its real orientation; the picture fills the glass
                this.box(div('oled-module', b), d.module).title = c.title;
                c.classList.add('glass');
                this.place(c, d.glass.cx, d.glass.cy);
                c.style.width = this.pct(d.glass.w, this.W);
                c.style.transform = `translate(-50%, -50%) rotate(${d.rotate || 0}deg)`;
                b.append(c);
                this.place(div('silk', b, d.label.text), d.label.x, d.label.y);
            }
            const fig = document.createElement('figure');
            const big = document.createElement('canvas');
            big.width = 128; big.height = 64; big.className = 'oled big';
            big.id = `big-oled-${d.n - 1}`;
            const cap = document.createElement('figcaption');
            cap.className = 'muted small';
            cap.textContent = `Display ${d.n}` + (d.rotate ? ' (as drawn; on the board it is turned)' : '');
            fig.append(big, cap);
            bigBox.append(fig);
            this.oled.push([c, big, d]);
        }
        this.sizeOleds();
        new ResizeObserver(() => this.sizeOleds()).observe(b);

        // pedal jacks: for orientation only (the sliders above the board play them)
        for (const p of L.pedals) {
            const j = p.body ? this.box(div('jack body', b), p.body) : this.place(div('jack', b), p.x, p.y);
            j.title = `Pedal ${p.n} jack${p.ref && p.body ? ` (${p.ref})` : ''}: use the slider above the board`;
        }

        // knobs
        this.knobs = L.knobs.map((k, i) => {
            const e = this.place(div('knob', b), k.x, k.y);
            e.innerHTML = `<svg viewBox="-50 -50 100 100">
                <circle class="ring" r="44"/>
                <path class="stored"/>
                <circle class="tgt" r="5"/>
                <circle class="cap" r="33"/>
                <line class="ptr" x1="0" y1="-12" x2="0" y2="-29"/>
            </svg>`;
            e.title = nameOf('knob', k);
            e.dataset.knob = k.n;
            if (k.label) this.place(div('silk', b, k.label.text), k.label.x, k.label.y);
            return { el: e, spec: k, id: i, stored: e.querySelector('.stored'), tgt: e.querySelector('.tgt'), ptr: e.querySelector('.ptr') };
        });

        // pads and their lights
        this.padEls = [];
        this.ledEls = [];
        L.pads.forEach((p, i) => {
            const e = this.place(div('pad', b), p.x, p.y);
            e.title = nameOf('pad', p) + (p.led ? '' : ' (no light)');
            e.dataset.pad = i;
            if (!p.led) e.classList.add('unlit');
            this.padEls[i] = e;
            if (p.led) {
                const led = this.place(div('led', b), p.led.x, p.led.y);
                led.append(document.createElement('i'));
                this.ledEls[i] = led.firstChild;
            }
            if (p.label) this.place(div('padnum', b, p.label.text), p.label.x, p.label.y);
        });

        // faders: top of travel = full scale
        this.faders = L.faders.map((f, i) => {
            if (f.body) this.box(div('fader-body', b), f.body);
            const slot = this.place(div('fader-slot', b), f.x, f.top - 1);
            slot.style.height = this.pct(f.bottom - f.top + 2, this.H);
            const stored = this.place(div('fader-stored', b), f.x, f.bottom);
            const cap = this.place(div('fader-cap', b), f.x, f.bottom);
            cap.title = nameOf('fader', f);
            cap.dataset.fader = f.n;
            if (f.label) this.place(div('silk', b, f.label.text), f.label.x, f.label.y);
            return { spec: f, id: this.nK + i, cap, stored };
        });

        // encoders
        this.encEls = L.encoders.map((en, i) => {
            const e = this.place(div('encoder', b), en.x, en.y);
            e.title = `${en.role ? nameOf('encoder', en) + ': ' : L.encoders.length > 1 ? `Encoder ${en.n}: ` : 'Encoder: '}wheel or arrows to turn, click to press, hold for a long press`;
            e.dataset.encoder = en.n;
            const mark = div('mark', e);
            (en.buttons || []).forEach(([bx, by], k) => {
                const steps = k === 0 ? -1 : 1;
                const bt = document.createElement('button');
                bt.className = 'enc-btn small';
                bt.textContent = steps < 0 ? '◀' : '▶';
                bt.title = (steps < 0 ? 'Turn left' : 'Turn right') + (L.encoders.length > 1 ? ` (encoder ${en.n})` : '');
                bt.tabIndex = -1;
                this.place(bt, bx, by);
                bt.addEventListener('click', () => this.turn(steps, i));
                b.append(bt);
            });
            if (en.label) this.place(div('silk', b, en.label.text), en.label.x, en.label.y);
            return { el: e, mark };
        });

        for (const s of L.silk || []) this.place(div('silk' + (s.align === 'left' ? ' left' : ''), b, s.text), s.x, s.y);

        // pedals (outside the board, above their jacks)
        const strip = $('pedal-strip');
        strip.innerHTML = '';
        this.pedalEls = this.pedal.map((p, i) => {
            const box = document.createElement('div');
            box.className = 'pedal';
            box.innerHTML = `<b>Pedal ${i + 1}</b>
              <label class="check small"><input type="checkbox"> plugged in</label>
              <input type="range" min="0" max="1000" value="0" disabled aria-label="Pedal ${i + 1} position">
              <span class="val mono">–</span>`;
            strip.append(box);
            const [plug, range] = box.querySelectorAll('input');
            plug.addEventListener('change', () => { p.plugged = plug.checked; range.disabled = !p.plugged; this.pushAnalog(); });
            range.addEventListener('input', () => { p.pos = range.value / 1000; this.pushAnalog(); });
            return { plug, range, val: box.querySelector('.val') };
        });
    }

    // Prototype cells: largest whole-number scale at which a 128 x 64 display (and its label)
    // fits its half of the display row, so the framebuffers stay crisp.
    sizeOleds() {
        const mm = this.board.clientWidth / this.W;
        if (!mm) return;
        const cells = this.oled.filter(([, , d]) => d.cell);
        if (!cells.length) return;
        const d = cells[0][2].cell;
        const s = Math.max(1, Math.min(Math.floor(((d.w - 2) * mm) / 128), Math.floor(((d.h - 3.5) * mm) / 64)));
        if (s === this.oledScale) return;
        this.oledScale = s;
        for (const [c] of cells) { c.style.width = `${128 * s}px`; c.style.height = `${64 * s}px`; }
    }

    // ---------------------------------------------------------------- input
    wire() {
        const b = this.board;
        // knobs: vertical drag, wheel
        this.knobs.forEach((k, i) => {
            this.dragValue(k.el, () => this.knobPos[i], (v) => { this.knobPos[i] = v; this.pushAnalog(); }, 170);
        });
        this.faders.forEach((f, i) => {
            this.dragValue(f.cap, () => this.faderPos[i], (v) => { this.faderPos[i] = v; this.pushAnalog(); }, null, f.spec.bottom - f.spec.top);
        });

        // pads
        this.padEls.forEach((el, i) => {
            const st = this.pads[i];
            el.addEventListener('pointerdown', (e) => {
                e.preventDefault();
                if (e.shiftKey) {
                    st.latched = !st.latched;
                    st.down = st.latched;
                } else {
                    st.latched = false;
                    st.down = true;
                    el.setPointerCapture(e.pointerId);
                }
                this.pushPad(i);
            });
            const up = () => { if (!st.latched && st.down) { st.down = false; this.pushPad(i); } };
            el.addEventListener('pointerup', up);
            el.addEventListener('pointercancel', up);
        });

        // encoders
        this.encEls.forEach(({ el }, i) => {
            let wheelAcc = 0;
            el.addEventListener('wheel', (e) => {
                e.preventDefault();
                wheelAcc += e.deltaY;
                while (Math.abs(wheelAcc) >= 40) {
                    const s = Math.sign(wheelAcc);
                    this.turn(s, i);
                    wheelAcc -= s * 40;
                }
            }, { passive: false });
            el.addEventListener('pointerdown', (e) => {
                e.preventDefault();
                el.setPointerCapture(e.pointerId);
                this.setEnc(true, i);
            });
            const encUp = () => this.setEnc(false, i);
            el.addEventListener('pointerup', encUp);
            el.addEventListener('pointercancel', encUp);
        });

        // keyboard: encoder 1 (the one the UI uses)
        b.addEventListener('keydown', (e) => {
            if (e.target !== b) return;
            if (e.key === 'ArrowRight' || e.key === 'ArrowDown') { this.turn(1); e.preventDefault(); }
            else if (e.key === 'ArrowLeft' || e.key === 'ArrowUp') { this.turn(-1); e.preventDefault(); }
            else if ((e.key === 'Enter' || e.key === ' ') && !e.repeat) { this.setEnc(true); e.preventDefault(); }
        });
        b.addEventListener('keyup', (e) => {
            if (e.key === 'Enter' || e.key === ' ') { this.setEnc(false); e.preventDefault(); }
        });
        b.addEventListener('blur', () => this.setEnc(false));

        // toolbar and panels
        $('sim-apply').addEventListener('click', () => this.boot(this.app.text));
        $('sim-power').addEventListener('click', () => this.boot(undefined));
        $('sim-noise').addEventListener('change', () => this.pushAnalog());
        $('label-send').addEventListener('click', () => this.sendTestLabel());
        $('label-text').addEventListener('keydown', (e) => { if (e.key === 'Enter') this.sendTestLabel(); });
        $('send-btn').addEventListener('click', () => {
            const n = (id, lo, hi) => Math.min(hi, Math.max(lo, Math.round(Number($(id).value) || 0)));
            this.hostSend({ type: $('send-type').value, channel: n('send-ch', 1, 16), number: n('send-num', 0, 127), value: n('send-val', 0, 127) }, 'panel');
        });
        $('midi-clear').addEventListener('click', () => { $('midi-log').innerHTML = ''; this.midiRows = 0; });
        $('webmidi-mode').addEventListener('change', async (e) => {
            const mode = e.target.value;
            this.midi.disable();
            let ok = false;
            if (mode !== 'off') {
                ok = await this.midi.enable(mode);
                if (!ok) e.target.value = 'off';
            }
            const follow = ok && mode === 'follow';
            $('webmidi-ports').hidden = !ok;
            $('webmidi-out-box').hidden = follow;
            $('webmidi-in-label').textContent = follow ? 'Board' : 'In';
            $('follow-box').hidden = !follow;
            if (follow) this.logMidiNote('— following the board: its messages are marked ⇐ board —');
        });
    }

    // Vertical drag (and wheel) on an element changes a 0..1 value. pxPerFull null = a fader:
    // the cap follows the pointer along its slot (travelMm long).
    dragValue(el, get, set, pxPerFull, travelMm = 0) {
        el.addEventListener('pointerdown', (e) => {
            e.preventDefault();
            el.setPointerCapture(e.pointerId);
            const y0 = e.clientY, v0 = get();
            const travelPx = (this.board.clientHeight * travelMm) / this.H;
            const move = (ev) => {
                const fine = ev.shiftKey ? 0.2 : 1;
                const per = pxPerFull ?? travelPx;
                set(clamp01(v0 - ((ev.clientY - y0) / per) * fine));
            };
            const up = () => {
                el.removeEventListener('pointermove', move);
                el.removeEventListener('pointerup', up);
                el.removeEventListener('pointercancel', up);
            };
            el.addEventListener('pointermove', move);
            el.addEventListener('pointerup', up);
            el.addEventListener('pointercancel', up);
        });
        el.addEventListener('wheel', (e) => {
            e.preventDefault();
            const step = (e.shiftKey ? 0.002 : 0.01) * Math.max(1, Math.min(5, Math.abs(e.deltaY) / 40));
            set(clamp01(get() - Math.sign(e.deltaY) * step));
        }, { passive: false });
    }

    toRaw(v) {
        const noise = $('sim-noise').checked ? Math.round((Math.random() - 0.5) * 6) : 0;
        return Math.min(4095, Math.max(0, Math.round(RAW_MIN + v * (RAW_MAX - RAW_MIN)) + noise));
    }

    pushAnalog() {
        const fw = this.fw;
        this.knobPos.forEach((v, i) => fw.setAnalog(i, this.toRaw(v)));
        this.faderPos.forEach((v, i) => fw.setAnalog(this.nK + i, this.toRaw(v)));
        this.pedal.forEach((p, i) => fw.setAnalog(this.nK + this.nF + i, p.plugged ? this.toRaw(p.pos) : 0));
    }

    // A click shorter than a few simulated ms (or one that falls between two animation frames)
    // would never be seen by the firmware: hold every press for at least MIN_PRESS_MS of
    // simulated time before releasing it.
    pushPad(i) {
        const st = this.pads[i];
        if (st.down) st.since = this.fw.millis();
        else if (this.fw.millis() - (st.since ?? -1e9) < MIN_PRESS_MS) { st.releasePending = true; this.showPad(i); return; }
        st.releasePending = false;
        this.fw.setPad(i, st.down);
        this.showPad(i);
    }

    showPad(i) {
        this.padEls[i].classList.toggle('down', this.pads[i].down);
        this.padEls[i].classList.toggle('latched', this.pads[i].latched);
    }

    turn(steps, i = 0) {
        this.fw.turnEncoder(steps, i);
        const en = this.encs[i];
        en.angle += steps * 12;   // 30 detents per turn
        this.encEls[i].mark.style.transform = `rotate(${en.angle}deg)`;
    }

    setEnc(down, i = 0) {
        const en = this.encs[i];
        if (en.down === down) return;
        en.down = down;
        this.encEls[i].el.classList.toggle('down', down);
        if (down) en.since = this.fw.millis();
        else if (this.fw.millis() - (en.since ?? -1e9) < MIN_PRESS_MS) { en.releasePending = true; return; }
        en.releasePending = false;
        this.fw.setEncoderPressed(down, i);
    }

    applyPendingReleases() {
        const now = this.fw.millis();
        this.pads.forEach((st, i) => {
            if (st.releasePending && !st.down && now - st.since >= MIN_PRESS_MS) { st.releasePending = false; this.fw.setPad(i, false); }
        });
        this.encs.forEach((en, i) => {
            if (en.releasePending && !en.down && now - en.since >= MIN_PRESS_MS) {
                en.releasePending = false;
                this.fw.setEncoderPressed(false, i);
            }
        });
    }

    // Following: put analog control `id` (knobs, faders, pedals in one list) where it reads
    // `raw`, as the core asked. A pedal that sends is plugged in.
    moveAnalogTo(id, raw) {
        const pos = (raw - RAW_MIN) / (RAW_MAX - RAW_MIN);
        if (id < this.nK) this.knobPos[id] = pos;
        else if (id < this.nK + this.nF) this.faderPos[id - this.nK] = pos;
        else {
            const i = id - this.nK - this.nF, p = this.pedal[i], el = this.pedalEls[i];
            if (!p) return;
            p.pos = pos;
            p.plugged = true;
            el.plug.checked = true;
            el.range.disabled = false;
            el.range.value = String(Math.round(clamp01(pos) * 1000));
        }
        this.pushAnalog();
    }

    // A message from the real board (follow mode): show it, then let the follower act on it.
    boardMessage(m) {
        const r = this.follower.handle(m);
        if (r.bankSwitched !== null) this.logMidiNote(`— board is in bank ${r.bankSwitched + 1}: simulator switched —`);
        const what = !r.ok ? `not followed: ${r.why}`
            : r.op === 'none' ? `${r.name}: ${r.why || 'nothing to do'}`
                : `${r.op} ${r.name}`;
        this.logMidi('board', { ...m, ms: this.fw.millis() }, what);
        $('follow-count').textContent = `${this.follower.followed} of ${this.follower.count} board messages followed`;
    }

    // The host (DAW) sends to the device.
    hostSend(m, from) {
        this.fw.midiIn(m.type, m.channel, m.number, m.value);
        this.logMidi('in', { ...m, ms: this.fw.millis() }, from);
    }

    // SysEx from the host (Live's names, LIVE_SYSEX.md, or the test-label panel).
    hostSysEx(bytes, from) {
        this.fw.sysexIn(bytes);
        this.logSysEx('in', bytes, from);
    }

    // The test-label panel: a name or value typed here reaches the device as if Live had sent it
    // (encoded by the firmware's own code, wasm dm_test_label).
    sendTestLabel() {
        const n = (id, lo, hi) => Math.min(hi, Math.max(lo, Math.round(Number($(id).value) || 0)));
        const what = $('label-kind').value, text = $('label-text').value;
        const bank = n('label-bank', 1, 8) - 1, index = n('label-index', 1, 128) - 1;
        const group = $('label-group').value === '' ? 127 : n('label-group', 1, 127) - 1;
        let bytes;
        if (what === 'clear') bytes = this.fw.testClear();
        else if (what === 'value') bytes = this.fw.testValue(bank, index, text);
        else bytes = this.fw.testLabel(bank, what, what === 'title' ? 0 : index, group, text);
        if (bytes) this.logSysEx('in', bytes, 'panel');
    }

    // One SysEx line in the MIDI panel, decoded by the firmware's own code.
    logSysEx(dir, bytes, from) {
        if ($('midi-pause').checked) return;
        const d = this.fw.describeSysEx(bytes);
        let what;
        if (!d.ours) what = `SysEx ${bytes.length} bytes (not ours)`;
        else if (!d.ok) what = `SysEx: ${d.why}`;
        else if (d.command === 'label') what = `Label bank ${d.bank + 1} ${d.kind}${d.kind === 'title' ? '' : ' ' + (d.index + 1)}${d.group < 127 ? ' (group ' + (d.group + 1) + ')' : ''} = "${d.text}"`;
        else if (d.command === 'value') what = `Value bank ${d.bank + 1} control ${d.control + 1} = "${d.text}"`;
        else if (d.command === 'hello') what = `Hello (names up to ${d.name_chars} characters)`;
        else what = 'Clear all names';
        const box = $('midi-log');
        const row = document.createElement('div');
        row.className = dir;
        const t = `<span class="t">${(this.fw.millis() / 1000).toFixed(3).padStart(8)}</span>`;
        row.innerHTML = `${t} ${dir === 'out' ? '→ out' : '← in '} `;
        row.append(document.createTextNode(what));
        if (from) {
            const f = document.createElement('span');
            f.className = 't';
            f.textContent = ` (${from})`;
            row.append(f);
        }
        box.prepend(row);
        if (++this.midiRows > 300) { box.lastChild.remove(); this.midiRows--; }
    }

    // ---------------------------------------------------------------- running
    boot(text) {
        const v = text !== undefined ? this.fw.validate(text) : null;
        this.pushAnalog();
        // Time restarts at 0: settle any release still being held back.
        this.pads.forEach((st, i) => { if (st.releasePending) { st.releasePending = false; this.fw.setPad(i, false); } st.since = undefined; });
        this.encs.forEach((en, i) => {
            if (en.releasePending) { en.releasePending = false; this.fw.setEncoderPressed(false, i); }
            en.since = undefined;
        });
        this.fw.boot(text);
        this.follower.reset();
        this.lastFlush.fill(-1);
        $('sim-last').textContent = '–';
        this.frac = 0;
        const msg = this.fw.message();
        const box = $('sim-message');
        if (msg) {
            box.hidden = false;
            box.className = 'notice' + (v && !v.ok ? ' err' : '');
            box.textContent = (v && !v.ok ? 'The config has an error, so the device started with its built-in setup, as the board would. ' : '') + `The device says: ${msg}`;
        } else {
            box.hidden = true;
        }
        $('sim-log').innerHTML = '';
        this.logMidiNote('— device restarted —');
    }

    frame(t) {
        requestAnimationFrame((tt) => this.frame(tt));
        const fw = this.fw;
        if (!fw.booted) return;
        const running = $('sim-run').checked;
        if (this.lastT === null) this.lastT = t;
        let dt = t - this.lastT;
        this.lastT = t;
        if (!running) return;
        dt = Math.min(dt, 100);   // a background tab or a stall does not make us run to catch up
        this.frac += dt;
        const ms = Math.floor(this.frac);
        this.frac -= ms;
        if ($('sim-noise').checked) this.pushAnalog();
        fw.step(ms);
        this.applyPendingReleases();

        // MIDI out: monitor and real port
        let last = null;
        const following = this.midi.following;
        for (const m of fw.takeMidiOut()) {
            this.logMidi('out', m, following ? 'simulated, not sent' : undefined);
            this.midi.send(m);   // does nothing while following
            last = m;
        }
        if (last) $('sim-last').textContent = shortMidi(last);
        for (const sx of fw.takeSysExOut()) {
            const sent = this.midi.sendSysEx(sx);
            this.logSysEx('out', sx, following ? 'simulated, not sent' : this.midi.enabled && !sent && !this.midi.sysex ? 'not sent: no SysEx access' : undefined);
        }
        const logs = fw.takeLog();
        if (logs.length) this.addLog(logs);
        if (this.visible) this.render();
    }

    render() {
        const fw = this.fw;
        const st = this.state = fw.state();
        const bankHue = st.banks[st.bank]?.hue ?? 200;

        // knobs
        this.knobs.forEach((k, i) => {
            const a = st.analog[i];
            const ang = (v) => (-135 + 270 * v) * Math.PI / 180;
            const pa = ang(this.knobPos[i]);
            k.ptr.setAttribute('x1', (12 * Math.sin(pa)).toFixed(2));
            k.ptr.setAttribute('y1', (-12 * Math.cos(pa)).toFixed(2));
            k.ptr.setAttribute('x2', (29 * Math.sin(pa)).toFixed(2));
            k.ptr.setAttribute('y2', (-29 * Math.cos(pa)).toFixed(2));
            const sa = ang(a.stored);
            const s0 = ang(0);
            const large = a.stored * 270 > 180 ? 1 : 0;
            const R = 44;
            k.stored.setAttribute('d', a.stored > 0.002
                ? `M ${R * Math.sin(s0)} ${-R * Math.cos(s0)} A ${R} ${R} 0 ${large} 1 ${(R * Math.sin(sa)).toFixed(2)} ${(-R * Math.cos(sa)).toFixed(2)}` : '');
            k.stored.style.stroke = a.picked ? hueCss(bankHue, 0.6, 0.6) : '#6b7686';
            k.tgt.style.display = a.picked ? 'none' : '';
            k.tgt.setAttribute('cx', (R * Math.sin(sa)).toFixed(2));
            k.tgt.setAttribute('cy', (-R * Math.cos(sa)).toFixed(2));
            k.tgt.style.fill = a.dir < 0 ? '#ff6b6b' : '#5b9bff';
            k.el.classList.toggle('waiting', !a.picked);
            k.el.title = `${nameOf('knob', k.spec)}: position ${Math.round(this.knobPos[i] * 127)}, stored ${Math.round(a.stored * 127)}${a.picked ? '' : ` (waiting: turn ${a.dir < 0 ? 'down' : 'up'})`}`;
        });
        // faders
        this.faders.forEach((f, i) => {
            const { top, bottom } = f.spec;
            const fy = bottom - this.faderPos[i] * (bottom - top);
            f.cap.style.top = this.pct(fy, this.H);
            const fs = st.analog[f.id];
            f.stored.style.top = this.pct(bottom - fs.stored * (bottom - top), this.H);
            f.stored.style.background = fs.picked ? 'var(--accent)' : (fs.dir < 0 ? '#ff5050' : '#4d8bff');
            const name = this.faders.length > 1 ? nameOf('fader', f.spec) : 'Fader';
            f.cap.title = `${name}: position ${Math.round(this.faderPos[i] * 127)}, stored ${Math.round(fs.stored * 127)}`;
        });
        // pedals
        this.pedalEls.forEach((p, i) => {
            const a = st.analog[this.nK + this.nF + i];
            p.val.textContent = this.pedal[i].plugged ? String(Math.round(a.stored * 127)) : '–';
        });
        // LEDs
        const leds = fw.leds();
        this.ledEls.forEach((el, i) => {
            if (el) el.style.background = ledCss(leds[i * 3], leds[i * 3 + 1], leds[i * 3 + 2]);
        });
        // displays: redraw only when the firmware flushed a new frame
        for (let i = 0; i < this.oled.length; ++i) {
            const n = fw.flushes(i);
            if (n === this.lastFlush[i]) continue;
            this.lastFlush[i] = n;
            this.drawOled(i, fw.framebuffer(i));
        }
        // bank
        this.renderBank(st);
    }

    drawOled(i, fb) {
        const [small, big] = this.oled[i];
        const ctx = small.getContext('2d');
        const img = ctx.createImageData(128, 64);
        const d = img.data;
        for (let p = 0; p < 128 * 64; ++p) {
            const on = fb[p];
            d[p * 4] = on ? 225 : 4;
            d[p * 4 + 1] = on ? 240 : 6;
            d[p * 4 + 2] = on ? 255 : 12;
            d[p * 4 + 3] = 255;
        }
        ctx.putImageData(img, 0, 0);
        big.getContext('2d').putImageData(img, 0, 0);
    }

    renderBank(st) {
        const key = `${st.bank}|${st.banks.map((b) => b.name + b.hue).join('|')}`;
        if (key === this.bankKey) return;
        this.bankKey = key;
        const b = st.banks[st.bank] || { name: '?', hue: 0 };
        const box = $('sim-bank');
        box.innerHTML = '';
        const sw = document.createElement('span');
        sw.className = 'swatch';
        sw.style.background = hueCss(b.hue);
        const name = document.createElement('b');
        name.textContent = b.name;
        const num = document.createElement('span');
        num.className = 'muted';
        num.textContent = `bank ${st.bank + 1} of ${st.banks.length}`;
        const others = document.createElement('span');
        others.className = 'others';
        st.banks.forEach((x, i) => {
            const s = document.createElement('span');
            s.style.background = hueCss(x.hue);
            s.title = `${i + 1}: ${x.name}`;
            if (i === st.bank) s.className = 'cur';
            others.append(s);
        });
        box.append(sw, name, num, others);
    }

    // ---------------------------------------------------------------- logs
    logMidi(dir, m, from) {
        if ($('midi-pause').checked) return;
        const box = $('midi-log');
        const row = document.createElement('div');
        row.className = dir;
        const t = `<span class="t">${(m.ms / 1000).toFixed(3).padStart(8)}</span>`;
        const what = m.type === 'cc' ? `CC   ${String(m.number).padStart(3)} = ${String(m.value).padStart(3)}`
            : `Note ${String(m.number).padStart(3)} ${m.value ? 'on ' + String(m.value).padStart(3) : 'off'}`;
        const arrow = dir === 'out' ? '→ out' : dir === 'board' ? '⇐ board' : '← in ';
        row.innerHTML = `${t} ${arrow} ch${String(m.channel).padEnd(2)} ${what}`;
        if (from) {
            const f = document.createElement('span');
            f.className = 't';
            f.textContent = ` (${from})`;
            row.append(f);
        }
        box.prepend(row);
        if (++this.midiRows > 300) { box.lastChild.remove(); this.midiRows--; }
    }

    logMidiNote(text) {
        const box = $('midi-log');
        const row = document.createElement('div');
        row.className = 't';
        row.textContent = text;
        box.prepend(row);
        this.midiRows++;
    }

    addLog(lines) {
        const box = $('sim-log');
        for (const l of lines) {
            const d = document.createElement('div');
            d.textContent = l;
            if (/^config\.json:|^No config/.test(l)) d.className = 'err';
            else if (/^config warning/.test(l)) d.className = 'warn';
            else if (/^config loaded/.test(l)) d.className = 'good';
            box.append(d);
        }
        while (box.childElementCount > 200) box.firstChild.remove();
        box.scrollTop = box.scrollHeight;
    }
}
