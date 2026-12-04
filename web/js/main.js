// Page start-up: load the firmware (WebAssembly), hold the config text shared by the three
// tabs, validate it with the firmware's own loader, and switch tabs.
import { loadFirmware, DEFAULT_BOARD } from './firmware.js';
import { Editor } from './editor.js';
import { Simulator } from './simulator.js';
import { DevicePanel } from './device.js';

const $ = (id) => document.getElementById(id);
const BOARD_KEY = 'density.board';

// The boards the page offers. layout: the simulator's drawing; example: "Reset to example".
// boards/proto.json and boards/proto.config.json are copies of hardware/density-proto/board/
// made by sync-boards.sh; the Large B3 files have no hardware folder and live in boards/.
const BOARDS = {
    density_proto: { layout: 'boards/proto.json', example: 'boards/proto.config.json', exampleName: 'hardware/density-proto/board/config.json' },
    density_large_b3: { layout: 'boards/large_b3.json', example: 'boards/large_b3.config.json', exampleName: 'web/boards/large_b3.config.json' },
};

function store(k, v) { try { if (v === null) localStorage.removeItem(k); else localStorage.setItem(k, v); } catch (e) { /* private mode */ } }
function recall(k) { try { return localStorage.getItem(k); } catch (e) { return null; } }

// The board chosen in the header, remembered between visits; the prototype by default.
let board = recall(BOARD_KEY);
if (!BOARDS[board]) board = DEFAULT_BOARD;
// Each board keeps its own editor draft (the prototype keeps the key it always had).
const DRAFT_KEY = board === DEFAULT_BOARD ? 'density.config.draft' : `density.config.draft.${board}`;

// The shared state. Tabs subscribe with app.on('text' | 'validation', fn).
const app = {
    fw: null,
    board,
    text: '',
    fileName: 'config.json',
    example: '',
    exampleName: BOARDS[board].exampleName,
    validation: null,   // { ok, error, line, warnings } for `text`
    _subs: { text: [], validation: [] },
    _timer: null,

    on(what, fn) { this._subs[what].push(fn); },
    _emit(what, ...a) { for (const fn of this._subs[what]) fn(...a); },

    // source: who changed it ('form', 'raw', 'file', 'device', ...) so it does not redraw itself.
    setText(text, source) {
        if (text === this.text) return;
        this.text = text;
        store(DRAFT_KEY, text);
        this._emit('text', text, source);
        clearTimeout(this._timer);
        this._timer = setTimeout(() => this.validateNow(), source === 'raw' ? 250 : 60);
    },
    validateNow() {
        clearTimeout(this._timer);
        if (!this.fw) return null;
        this.validation = this.fw.validate(this.text);
        this._emit('validation', this.validation);
        showStatus(this.validation);
        return this.validation;
    },
};

function showStatus(v) {
    const s = $('status');
    if (!v) return;
    if (!v.ok) {
        s.className = 'status err';
        s.textContent = 'Config error' + (v.line ? ` (line ${v.line})` : '');
        s.title = v.error;
    } else if (v.warnings.length) {
        s.className = 'status warn';
        s.textContent = `Valid, ${v.warnings.length} warning${v.warnings.length > 1 ? 's' : ''}`;
        s.title = v.warnings.join('\n');
    } else {
        s.className = 'status ok';
        s.textContent = 'Valid config';
        s.title = 'Accepted by the firmware\'s own loader';
    }
}

// ------------------------------------------------------------------ tabs
const tabs = ['editor', 'sim', 'device'];
const listeners = [];
function showTab(name) {
    if (!tabs.includes(name)) name = 'editor';
    for (const t of tabs) {
        $('tab-' + t).hidden = t !== name;
        document.querySelector(`.tabs [data-tab=${t}]`).setAttribute('aria-selected', String(t === name));
    }
    store('density.tab', name);
    if (location.hash !== '#' + name) history.replaceState(null, '', '#' + name);
    for (const fn of listeners) fn(name);
}
document.querySelectorAll('.tabs button').forEach((b) => b.addEventListener('click', () => showTab(b.dataset.tab)));
window.addEventListener('hashchange', () => showTab(location.hash.slice(1)));

// ------------------------------------------------------------------ start
// Board selector: a change reloads the page, so the core, the simulator and the editor all
// start again for the new board (each board keeps its own draft).
const boardSel = $('board-select');
boardSel.value = board;
boardSel.addEventListener('change', () => {
    store(BOARD_KEY, boardSel.value);
    location.reload();
});

async function start() {
    let layout;
    try {
        app.fw = await loadFirmware({}, board);
        const r = await fetch(BOARDS[board].layout);
        if (!r.ok) throw new Error(`${BOARDS[board].layout}: HTTP ${r.status}`);
        layout = await r.json();
    } catch (e) {
        const s = $('status');
        s.className = 'status err';
        s.textContent = 'Could not load the firmware (WebAssembly)';
        s.title = String(e);
        document.querySelector('main').insertAdjacentHTML('afterbegin',
            `<div class="notice err">Could not load <code>wasm/density.wasm</code>: ${String(e).replace(/</g, '&lt;')}.
             Serve this folder over http (for example <code>python3 -m http.server</code> in <code>web</code>); opening the file directly does not work.</div>`);
        return;
    }

    try {
        const r = await fetch(BOARDS[board].example);
        if (r.ok) app.example = await r.text();
    } catch (e) { /* no example: reset is disabled */ }

    const draft = recall(DRAFT_KEY);
    app.text = draft !== null && draft.trim() ? draft : app.example;

    const editor = new Editor(app);
    const sim = new Simulator(app, layout);
    const wide = layout.width > 200;
    document.querySelector('.sim-layout').classList.toggle('wide', wide);
    $('sim-zoom-box').hidden = !wide;
    $('sim-hint-extra').hidden = !wide;
    const zoom = $('sim-zoom');
    const ZOOM_KEY = `density.zoom.${board}`;
    const setZoom = (z) => { $('board').style.setProperty('--zoom', `${Number(z) * 100}%`); store(ZOOM_KEY, z); };
    if (wide) { zoom.value = recall(ZOOM_KEY) || '1'; if (!zoom.value) zoom.value = '1'; setZoom(zoom.value); }
    zoom.addEventListener('change', () => setZoom(zoom.value));
    const device = new DevicePanel(app);
    listeners.push((t) => sim.setVisible(t === 'sim'));
    listeners.push((t) => device.setVisible(t === 'device'));
    editor.load(app.text);
    app.validateNow();
    sim.boot(app.text);

    showTab(location.hash.slice(1) || recall('density.tab') || 'editor');

    try {
        const bi = await (await fetch('wasm/build-info.json')).json();
        $('foot').textContent = `Firmware core ${bi.core_commit}${bi.core_dirty ? ' (with uncommitted changes)' : ''}, built ${bi.built.replace('T', ' ').replace('Z', ' UTC')} with Emscripten ${bi.emscripten}. Validation and simulation run the firmware's own code.`;
    } catch (e) { /* optional */ }
}

start();
