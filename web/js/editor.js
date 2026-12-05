// The Editor tab: a form for config.json beside its raw text. Either one can be edited; the
// other follows. The form edits a parsed copy of the JSON in place, so keys it does not know
// (notes such as "_why", "calibration", anything new) are kept as they are. Field names,
// defaults and limits are from CONFIG.md; whether the result is valid is decided only by the
// firmware's loader (app.validation).
import { parseJsonc, formatJson, hasComments } from './jsonc.js';

const $ = (id) => document.getElementById(id);

// Canonical key order per object, for placing keys the form adds (CONFIG.md order).
const ORDER = {
    top: ['name', 'midi_channel', 'led_brightness', 'pickup_tolerance', 'pickup_enabled', 'boot_animation', 'pickup_indicator', 'live_labels', 'live_display', 'banks', 'filter', 'calibration', 'groups'],
    bank: ['name', 'hue'],
    filter: ['knob', 'fader', 'pedal'],
    filterKind: ['smoothing', 'deadband', 'settle_ms'],
    group: ['name', 'banks', 'controls', 'pads', 'action', 'first_bank', 'send', 'shared', 'pickup', 'invert', 'on_value', 'off_value', 'led'],
    send: ['type', 'first', 'bank_offset', 'channel'],
    led: ['mode', 'hue', 'sat', 'val', 'floor', 'effect', 'period_ms', 'source'],
};
const KNOWN_GROUP_KEYS = new Set(ORDER.group);
const MAX_BANKS = 8;

function el(tag, attrs = {}, ...kids) {
    const e = document.createElement(tag);
    for (const [k, v] of Object.entries(attrs)) {
        if (v === undefined || v === null || v === false) continue;
        if (k === 'class') e.className = v;
        else if (k === 'text') e.textContent = v;
        else if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
        else e.setAttribute(k, v === true ? '' : v);
    }
    for (const kid of kids.flat()) if (kid !== null && kid !== undefined && kid !== false) e.append(kid);
    return e;
}

export function hueCss(h, s = 1, l = 0.5) { return `hsl(${Number(h) || 0} ${Math.round(s * 100)}% ${Math.round(l * 100)}%)`; }

const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);
const orderFor = (path) => {
    const last = path[path.length - 1];
    if (path.length === 0) return ORDER.top;
    if (path[0] === 'banks' && path.length === 2) return ORDER.bank;
    if (path[0] === 'filter' && path.length === 1) return ORDER.filter;
    if (path[0] === 'filter' && path.length === 2) return ORDER.filterKind;
    if (path[0] === 'groups' && path.length === 2) return ORDER.group;
    if (last === 'send') return ORDER.send;
    if (last === 'led') return ORDER.led;
    return [];
};

// Insert or replace obj[key] keeping canonical order among known keys.
function putKey(obj, key, value, order) {
    if (Object.prototype.hasOwnProperty.call(obj, key) || !order.includes(key)) { obj[key] = value; return; }
    const rank = order.indexOf(key);
    const entries = Object.entries(obj);
    let at = entries.length;
    for (let i = 0; i < entries.length; ++i) {
        const r = order.indexOf(entries[i][0]);
        if (r > rank) { at = i; break; }
    }
    entries.splice(at, 0, [key, value]);
    for (const k of Object.keys(obj)) delete obj[k];
    for (const [k, v] of entries) obj[k] = v;
}

function getPath(root, path) {
    let o = root;
    for (const k of path) { if (o === null || typeof o !== 'object') return undefined; o = o[k]; }
    return o;
}

// Set a value at path, creating intermediate objects. undefined removes the key, and then
// removes optional nested objects (send, led, a filter kind, filter) left empty.
function setPath(root, path, value) {
    const parents = [root];
    let o = root;
    for (let i = 0; i < path.length - 1; ++i) {
        const k = path[i];
        if (!isObj(o[k]) && !Array.isArray(o[k])) {
            if (value === undefined) return;
            putKey(o, k, {}, orderFor(path.slice(0, i)));
        }
        o = o[k];
        parents.push(o);
    }
    const key = path[path.length - 1];
    if (value === undefined) delete o[key];
    else putKey(o, key, value, orderFor(path.slice(0, -1)));
    // prune empty optional objects
    for (let i = path.length - 2; i >= 0; --i) {
        const k = path[i];
        const parent = parents[i];
        if (isObj(parent[k]) && Object.keys(parent[k]).length === 0 && ['send', 'led', 'filter', 'knob', 'fader', 'pedal'].includes(k)) delete parent[k];
        else break;
    }
}

export class Editor {
    constructor(app) {
        this.app = app;
        this.doc = null;
        this.open = new Set([0]);   // expanded group cards
        this.form = $('config-form');
        this.raw = $('raw');
        this.gutter = $('gutter');
        this.mark = $('line-mark');
        this.errLine = null;
        this.errGroup = null;
        this.lineCount = 0;

        this.raw.addEventListener('input', () => {
            this.updateGutter();
            this.app.setText(this.raw.value, 'raw');
        });
        this.raw.addEventListener('scroll', () => this.syncScroll());
        this.raw.addEventListener('keyup', () => this.showPos());
        this.raw.addEventListener('click', () => this.showPos());
        this.raw.addEventListener('keydown', (e) => {   // Tab inserts two spaces
            if (e.key === 'Tab' && !e.shiftKey && !e.metaKey && !e.ctrlKey) {
                e.preventDefault();
                document.execCommand('insertText', false, '  ');
            }
        });

        let rawTimer = null;
        app.on('text', (text, source) => {
            if (source !== 'raw' && this.raw.value !== text) {
                const top = this.raw.scrollTop;
                this.raw.value = text;
                this.raw.scrollTop = top;
                this.updateGutter();
            }
            if (source === 'form') return;
            clearTimeout(rawTimer);
            rawTimer = setTimeout(() => this.parseAndRender(), source === 'raw' ? 300 : 0);
        });
        app.on('validation', (v) => this.showValidation(v));
        // Re-render once focus leaves the form if a raw edit arrived meanwhile.
        this.form.addEventListener('focusout', () => setTimeout(() => {
            if (this.pendingRender && !this.form.contains(document.activeElement)) this.render();
        }, 0));

        $('btn-open').addEventListener('click', () => $('file-input').click());
        $('file-input').addEventListener('change', (e) => this.openFile(e.target.files[0]));
        $('btn-save').addEventListener('click', () => this.saveFile());
        $('btn-example').addEventListener('click', () => {
            if (!app.example) return;
            if (app.text !== app.example && !confirm(`Replace the editor contents with the example config (${app.exampleName || 'the example config'})?`)) return;
            app.fileName = 'config.json';
            $('file-name').textContent = '';
            app.setText(app.example, 'example');
        });
        $('btn-example').disabled = !app.example;
        // Drop a file anywhere on the editor.
        $('tab-editor').addEventListener('dragover', (e) => { e.preventDefault(); });
        $('tab-editor').addEventListener('drop', (e) => {
            e.preventDefault();
            if (e.dataTransfer.files[0]) this.openFile(e.dataTransfer.files[0]);
        });
    }

    load(text) {
        this.raw.value = text;
        this.updateGutter();
        this.parseAndRender();
    }

    // ---------------------------------------------------------------- files
    async openFile(file) {
        if (!file) return;
        const text = await file.text();
        this.app.fileName = file.name;
        $('file-name').textContent = file.name;
        this.app.setText(text, 'file');
        $('file-input').value = '';
    }

    saveFile() {
        const blob = new Blob([this.app.text], { type: 'application/json' });
        const a = el('a', { href: URL.createObjectURL(blob), download: this.app.fileName || 'config.json' });
        document.body.append(a);
        a.click();
        a.remove();
        setTimeout(() => URL.revokeObjectURL(a.href), 1000);
    }

    // ---------------------------------------------------------------- raw text
    updateGutter() {
        const n = this.raw.value.split('\n').length;
        if (n !== this.lineCount || this.gutterErr !== this.errLine) {
            this.lineCount = n;
            this.gutterErr = this.errLine;
            let s = '';
            for (let i = 1; i <= n; ++i) s += (i === this.errLine ? `<span class="bad">${i}</span>` : i) + '\n';
            this.gutter.innerHTML = s;
        }
        this.syncScroll();
    }

    syncScroll() {
        this.gutter.scrollTop = this.raw.scrollTop;
        if (this.errLine) {
            this.mark.hidden = false;
            this.mark.style.top = `${8 + (this.errLine - 1) * 18 - this.raw.scrollTop}px`;
        } else {
            this.mark.hidden = true;
        }
    }

    showPos() {
        const before = this.raw.value.slice(0, this.raw.selectionStart);
        const line = before.split('\n').length;
        const col = before.length - before.lastIndexOf('\n');
        $('raw-pos').textContent = `line ${line}, col ${col}`;
    }

    goToLine(line) {
        const lines = this.raw.value.split('\n');
        let pos = 0;
        for (let i = 0; i < line - 1 && i < lines.length; ++i) pos += lines[i].length + 1;
        this.raw.focus();
        this.raw.setSelectionRange(pos, pos + (lines[line - 1] || '').length);
        this.raw.scrollTop = Math.max(0, (line - 6) * 18);
        this.showPos();
    }

    // ---------------------------------------------------------------- validation
    showValidation(v) {
        const box = $('validation');
        box.innerHTML = '';
        this.errLine = v.ok ? null : v.line;
        if (!v.ok) {
            box.className = 'validation err';
            const msg = el('div', { class: 'msg' }, el('b', { text: 'The firmware would refuse this config: ' }), v.error);
            box.append(msg);
            if (v.line) {
                box.append(el('div', {}, el('a', { href: '#', onclick: (e) => { e.preventDefault(); this.goToLine(v.line); } }, `Go to line ${v.line}`)));
            }
            box.append(el('div', { class: 'muted small', text: 'On the board this file would be ignored and the built-in setup used, with this message on the About page.' }));
        } else {
            box.className = 'validation ok';
            const banks = v.banks === 1 ? '1 bank' : `${v.banks} banks`;
            box.append(el('div', {}, `Valid: the firmware's loader accepts it ("${v.name}", ${banks}).`));
            if (v.warnings.length) {
                box.append(el('div', { class: 'small', text: 'Warnings (allowed, but check they are intended):' }));
                box.append(el('ul', {}, v.warnings.map((w) => el('li', { text: w }))));
            }
        }
        // group N in the message: mark that card
        const m = !v.ok && /^group (\d+)/.exec(v.error);
        this.errGroup = m ? Number(m[1]) - 1 : null;
        this.form.querySelectorAll('.group').forEach((g, i) => g.classList.toggle('err', i === this.errGroup));
        if (this.errGroup !== null) {
            const card = this.form.querySelectorAll('.group')[this.errGroup];
            if (card && !card.classList.contains('open')) { card.classList.add('open'); this.open.add(this.errGroup); }
        }
        this.gutterErr = undefined;
        this.updateGutter();
    }

    // ---------------------------------------------------------------- form <-> doc
    parseAndRender() {
        const text = this.app.text;
        const p = parseJsonc(text);
        $('form-comments').hidden = !(p.ok && hasComments(text));
        if (!p.ok || !isObj(p.value)) {
            this.doc = null;
            const b = $('form-blocked');
            b.hidden = false;
            b.textContent = p.ok ? 'The config must be a JSON object { … }. Fix it in the text to use the form.'
                                 : 'The text is not valid JSON, so the form is paused. Fix it in the text (the message above says where).';
            this.form.classList.add('blocked');
            this.form.inert = true;
            this.form.style.opacity = 0.45;
            return;
        }
        $('form-blocked').hidden = true;
        this.form.inert = false;
        this.form.style.opacity = '';
        this.doc = p.value;
        // Do not rebuild under the user's fingers.
        if (this.form.contains(document.activeElement) && document.activeElement !== this.form) {
            this.pendingRender = true;
            return;
        }
        this.render();
    }

    commit({ rerender = false } = {}) {
        const text = formatJson(this.doc);
        $('form-comments').hidden = true;
        this.app.setText(text, 'form');
        if (rerender) this.render();
        else this.refreshSummaries();
    }

    set(path, value) {
        setPath(this.doc, path, value);
        this.commit();
    }

    // ---------------------------------------------------------------- field builders
    field(label, input, opts = {}) {
        return el('label', { class: 'field' + (opts.wide ? ' wide' : ''), title: opts.title },
            el('span', {}, label, opts.def !== undefined ? el('span', { class: 'muted', text: ` (default ${opts.def})` }) : null), input);
    }

    num(label, path, { min, max, step = 'any', def, int = false, title, wide } = {}) {
        const v = getPath(this.doc, path);
        const inp = el('input', { type: 'number', min, max, step: int ? 1 : step, placeholder: def !== undefined ? String(def) : '', value: v ?? '' });
        if (v !== undefined && typeof v !== 'number') { inp.type = 'text'; inp.value = JSON.stringify(v); }
        inp.addEventListener('input', () => {
            const s = inp.value.trim();
            if (s === '') return this.set(path, undefined);
            const n = Number(s);
            if (Number.isFinite(n)) this.set(path, n);
        });
        return this.field(label, inp, { def, title, wide });
    }

    text(label, path, { def, title, wide, placeholder } = {}) {
        const v = getPath(this.doc, path);
        const inp = el('input', { type: 'text', value: v ?? '', placeholder: placeholder ?? (def !== undefined ? String(def) : '') });
        if (v !== undefined && typeof v !== 'string') inp.value = JSON.stringify(v);
        inp.addEventListener('input', () => this.set(path, inp.value === '' ? undefined : inp.value));
        return this.field(label, inp, { title, wide });
    }

    // options: [[value, label]]; '' means "not set"
    select(label, path, options, { title, def, onchange } = {}) {
        const v = getPath(this.doc, path);
        const sel = el('select', {}, options.map(([val, lab]) => el('option', { value: val, text: lab })));
        const cur = v === undefined ? '' : String(v);
        if (!options.some(([val]) => val === cur)) sel.append(el('option', { value: cur, text: `${cur} (?)` }));
        sel.value = cur;
        sel.addEventListener('change', () => {
            let val = sel.value;
            if (val === '') val = undefined;
            else if (val === 'true') val = true;
            else if (val === 'false') val = false;
            this.set(path, val);
            if (onchange) onchange(val);
        });
        return this.field(label, sel, { title, def });
    }

    bool(label, path, { title, def = 'false' } = {}) {
        return this.select(label, path, [['', `(default: ${def})`], ['true', 'true'], ['false', 'false']], { title });
    }

    // A selector or list of selectors as "knob1-4, knob9-12".
    selector(label, path, { placeholder, title } = {}) {
        const v = getPath(this.doc, path);
        const inp = el('input', { type: 'text', placeholder, value: Array.isArray(v) ? v.join(', ') : (v ?? '') });
        inp.addEventListener('input', () => {
            const parts = inp.value.split(',').map((s) => s.trim()).filter(Boolean);
            this.set(path, parts.length === 0 ? undefined : parts.length === 1 ? parts[0] : parts);
        });
        return this.field(label, inp, { title });
    }

    // Hue 0-360 with slider and swatch; allowBank adds the "bank" choice (LED hue).
    hue(label, path, { def = 200, allowBank = false, sat = () => 1 } = {}) {
        const v = getPath(this.doc, path);
        const sw = el('span', { class: 'swatch' });
        const slider = el('input', { type: 'range', class: 'hue', min: 0, max: 360, step: 1 });
        const box = el('input', { type: 'number', min: 0, max: 360, step: 'any', placeholder: String(def) });
        let mode = null;
        const paint = () => {
            const isBank = mode && mode.value === 'bank';
            const isUnset = mode ? mode.value === '' : box.value === '';
            const h = box.value === '' ? def : Number(box.value);
            slider.disabled = box.disabled = !!mode && (isBank || isUnset);
            sw.style.background = isBank ? 'conic-gradient(hsl(0 90% 50%), hsl(120 90% 50%), hsl(240 90% 50%), hsl(360 90% 50%))'
                : isUnset && mode ? 'transparent' : hueCss(h, sat());
            slider.value = h;
        };
        if (typeof v === 'number') box.value = v;
        const write = () => {
            if (mode && mode.value === 'bank') return this.set(path, 'bank');
            if (mode && mode.value === '') return this.set(path, undefined);
            const s = box.value.trim();
            this.set(path, s === '' ? undefined : Number(s));
        };
        slider.addEventListener('input', () => { box.value = slider.value; paint(); write(); });
        box.addEventListener('input', () => { paint(); write(); });
        const row = el('div', { class: 'with-swatch' });
        if (allowBank) {
            mode = el('select', {}, el('option', { value: '', text: '(unchanged)' }), el('option', { value: 'bank', text: 'bank' }), el('option', { value: 'num', text: 'hue' }));
            mode.value = v === undefined ? '' : v === 'bank' ? 'bank' : 'num';
            if (typeof v !== 'number' && v !== undefined && v !== 'bank') { mode.append(el('option', { value: 'raw', text: JSON.stringify(v) })); mode.value = 'raw'; }
            mode.addEventListener('change', () => { if (mode.value === 'num' && box.value === '') box.value = def; paint(); write(); });
            row.append(mode);
        }
        row.append(sw, slider, box);
        paint();
        return this.field(label, row, { title: allowBank ? '"bank" = the current bank\'s colour (on a bank_select pad: the colour of the bank it selects)' : undefined });
    }

    // ---------------------------------------------------------------- render
    render() {
        this.pendingRender = false;
        const d = this.doc;
        const f = this.form;
        f.innerHTML = '';

        // device
        f.append(el('fieldset', {}, el('legend', { text: 'Device' }),
            el('div', { class: 'grid' },
                this.text('Name', ['name'], { def: 'Default', title: 'Shown on the display' }),
                this.num('MIDI channel', ['midi_channel'], { min: 1, max: 16, int: true, def: 1, title: 'Channel (1-16) for everything that does not set its own' }),
                this.num('LED brightness', ['led_brightness'], { min: 0, max: 1, step: 0.05, def: 0.5, title: 'Overall light level, 0 to 1' }),
                this.num('Pickup tolerance', ['pickup_tolerance'], { min: 0.012, max: 0.5, step: 0.005, def: 0.03, title: 'How close (fraction of travel) a control must come to its stored value to be picked up. 0.012 to 0.5' }),
                this.bool('Pickup switch', ['pickup_enabled'], { def: 'true', title: 'The pickup switch for the whole controller. Off: every control sends as soon as it moves, as if its group were in jump mode, and no pad blinks. On: each group follows its own pickup setting. Can be overridden on the device\'s Settings page' }),
                this.bool('Start-up rainbow', ['boot_animation'], { def: 'true', title: 'A block of rainbow colour runs once along the pads when the controller starts' }),
                this.bool('Pickup indicator', ['pickup_indicator'], { def: 'true', title: 'A pad blinks red (turn down) or blue (turn up) while its knob waits to be picked up. Off: no blinking, the pad shows its normal light; pickup still applies. Can be overridden on the device\'s Settings page' }),
                this.bool('Names from Live', ['live_labels'], { def: 'true', title: 'Show the device, parameter and value names the Live script sends (LIVE_SYSEX.md) on display 2. Off: ignore them; display 2 works as without Live' }))));

        // banks
        const banks = Array.isArray(d.banks) ? d.banks : null;
        const bf = el('fieldset', {}, el('legend', { text: 'Banks' }));
        if (d.banks !== undefined && !banks) {
            bf.append(el('p', { class: 'muted', text: '"banks" is not a list; edit it in the text.' }));
        } else {
            const list = banks || [];
            if (!list.length) bf.append(el('p', { class: 'muted', text: 'No banks listed: one bank, "Bank 1".' }));
            list.forEach((b, i) => {
                if (!isObj(b)) { bf.append(el('div', { class: 'muted', text: `Bank ${i + 1}: not an object; edit it in the text.` })); return; }
                const nameIn = el('input', { type: 'text', value: b.name ?? '', placeholder: `Bank ${i + 1}` });
                nameIn.addEventListener('input', () => this.set(['banks', i, 'name'], nameIn.value === '' ? undefined : nameIn.value));
                const hueField = this.hue('', ['banks', i, 'hue'], { def: 200 });
                const row = el('div', { class: 'bank-row' },
                    el('span', { class: 'num', text: String(i + 1) }), nameIn,
                    el('div', { class: 'hue' }, hueField.querySelector('.with-swatch')),
                    el('span', {},
                        el('button', { type: 'button', class: 'icon', title: 'Move up', disabled: i === 0, onclick: () => this.moveItem(['banks'], i, -1) }, '↑'),
                        el('button', { type: 'button', class: 'icon', title: 'Move down', disabled: i === list.length - 1, onclick: () => this.moveItem(['banks'], i, 1) }, '↓'),
                        el('button', { type: 'button', class: 'icon danger', title: 'Remove bank', onclick: () => this.removeItem(['banks'], i) }, '✕')));
                bf.append(row);
            });
            bf.append(el('div', {}, el('button', { type: 'button', disabled: list.length >= MAX_BANKS, onclick: () => {
                if (!Array.isArray(this.doc.banks)) setPath(this.doc, ['banks'], []);
                const hues = [120, 180, 280, 30, 0, 60, 220, 330];
                this.doc.banks.push({ name: `Bank ${this.doc.banks.length + 1}`, hue: hues[this.doc.banks.length % 8] });
                this.commit({ rerender: true });
            } }, '+ Add bank'), el('span', { class: 'muted small', text: `  at most ${MAX_BANKS}` })));
        }
        f.append(bf);

        // filter
        const ff = el('fieldset', {}, el('legend', { text: 'Smoothing (filter)' }));
        if (d.filter !== undefined && !isObj(d.filter)) {
            ff.append(el('p', { class: 'muted', text: '"filter" is not an object; edit it in the text.' }));
        } else {
            for (const kind of ['knob', 'fader', 'pedal']) {
                ff.append(el('div', { class: 'filter-row' },
                    el('b', { text: kind[0].toUpperCase() + kind.slice(1) + 's' }),
                    this.num('Smoothing', ['filter', kind, 'smoothing'], { min: 0, max: 1, step: 0.05, def: 0.2, title: 'Share of each new reading taken while still. Lower is smoother but slower.' }),
                    this.num('Dead band', ['filter', kind, 'deadband'], { min: 0.001, max: 0.5, step: 0.001, def: 0.006, title: 'Fraction of travel a control must move before it counts as touched. 0.001-0.5' }),
                    this.num('Settle ms', ['filter', kind, 'settle_ms'], { min: 20, max: 60000, int: true, def: 300, title: 'After this long without movement the control is still again. 20-60000' })));
            }
        }
        f.append(ff);
        if (d.calibration !== undefined) {
            f.append(el('p', { class: 'hint-line' }, 'This file sets ', el('code', { text: 'calibration' }), ' (end stops); it is kept as it is. Edit it in the text, or use the pedal calibration page on the device.'));
        }

        // groups
        const gf = el('fieldset', {}, el('legend', { text: 'Groups' }),
            el('p', { class: 'hint-line', style: 'margin:0 0 8px', text: 'Applied in order; later groups win for the settings they mention. Empty fields are left unchanged.' }));
        if (d.groups !== undefined && !Array.isArray(d.groups)) {
            gf.append(el('p', { class: 'muted', text: '"groups" is not a list; edit it in the text.' }));
        } else {
            const groups = d.groups || [];
            groups.forEach((g, i) => gf.append(this.groupCard(g, i, groups.length)));
            gf.append(el('div', { class: 'row-buttons' },
                el('button', { type: 'button', onclick: () => this.addGroup({ name: 'knobs', controls: 'knob1-16', send: { type: 'cc', first: 16 } }) }, '+ Controls group'),
                el('button', { type: 'button', onclick: () => this.addGroup({ name: 'pads', pads: 'pad1-16', action: 'momentary', send: { type: 'note', first: 36 } }) }, '+ Pads group'),
                el('button', { type: 'button', onclick: () => this.addGroup({ name: 'new group' }) }, '+ Empty group')));
        }
        f.append(gf);

        const extra = Object.keys(d).filter((k) => !ORDER.top.includes(k));
        if (extra.length) f.append(el('p', { class: 'hint-line', text: `Other top-level keys kept as they are: ${extra.join(', ')}` }));

        if (this.app.validation) this.showValidation(this.app.validation);
    }

    numBanks() { return Array.isArray(this.doc.banks) && this.doc.banks.length ? this.doc.banks.length : 1; }
    bankHue(i) { const b = Array.isArray(this.doc.banks) ? this.doc.banks[i] : null; return b && typeof b.hue === 'number' ? b.hue : 200; }

    summary(g) {
        const bits = [];
        const sel = (v) => (Array.isArray(v) ? v.join(',') : v);
        if (g.controls) bits.push(sel(g.controls));
        if (g.pads) bits.push(sel(g.pads));
        if (Array.isArray(g.banks)) bits.push(`bank${g.banks.length > 1 ? 's' : ''} ${g.banks.join(',')}`);
        if (g.action) bits.push(g.action);
        if (isObj(g.send)) bits.push(`${g.send.type ?? '?'} ${g.send.first ?? '?'}${g.send.bank_offset ? ` +${g.send.bank_offset}/bank` : ''}`);
        if (g.shared === true) bits.push('shared');
        if (g.pickup) bits.push(g.pickup);
        if (isObj(g.led) && g.led.mode) bits.push(`led ${g.led.mode}`);
        return bits.join(' · ');
    }

    refreshSummaries() {
        const groups = Array.isArray(this.doc?.groups) ? this.doc.groups : [];
        this.form.querySelectorAll('.group').forEach((card, i) => {
            const g = groups[i];
            if (!isObj(g)) return;
            card.querySelector('.gname').textContent = g.name || `(group ${i + 1})`;
            card.querySelector('.gsum').textContent = this.summary(g);
        });
    }

    groupCard(g, i, n) {
        const card = el('div', { class: 'group' + (this.open.has(i) ? ' open' : '') });
        if (!isObj(g)) {
            card.append(el('header', {}, el('span', { class: 'gnum', text: `${i + 1}` }), el('span', { class: 'gsum', text: 'not an object; edit it in the text' }),
                el('button', { type: 'button', class: 'icon danger', onclick: () => this.removeItem(['groups'], i) }, '✕')));
            return card;
        }
        const P = (...k) => ['groups', i, ...k];
        const stop = (fn) => (e) => { e.stopPropagation(); fn(); };
        const header = el('header', { onclick: () => { card.classList.toggle('open'); card.classList.contains('open') ? this.open.add(i) : this.open.delete(i); } },
            el('span', { class: 'tw', text: '▸' }),
            el('span', { class: 'gnum', text: `${i + 1}` }),
            el('span', { class: 'gname', text: g.name || `(group ${i + 1})` }),
            el('span', { class: 'gsum', text: this.summary(g) }),
            el('button', { type: 'button', class: 'icon', title: 'Move up', disabled: i === 0, onclick: stop(() => this.moveItem(['groups'], i, -1)) }, '↑'),
            el('button', { type: 'button', class: 'icon', title: 'Move down', disabled: i === n - 1, onclick: stop(() => this.moveItem(['groups'], i, 1)) }, '↓'),
            el('button', { type: 'button', class: 'icon', title: 'Duplicate', onclick: stop(() => this.duplicateGroup(i)) }, '⧉'),
            el('button', { type: 'button', class: 'icon danger', title: 'Remove group', onclick: stop(() => { if (confirm(`Remove group ${i + 1} (${g.name || 'unnamed'})?`)) this.removeItem(['groups'], i); }) }, '✕'));
        const body = el('div', { class: 'body' });
        card.append(header, body);

        const nb = this.numBanks();
        // bank restriction
        const listed = Array.isArray(g.banks) ? g.banks : [];
        const maxShown = Math.max(nb, ...listed.filter((x) => typeof x === 'number'));
        const checks = [];
        for (let b = 1; b <= maxShown; ++b) {
            const cb = el('input', { type: 'checkbox', checked: listed.includes(b) });
            cb.addEventListener('change', () => {
                const cur = Array.isArray(getPath(this.doc, P('banks'))) ? getPath(this.doc, P('banks')).slice() : [];
                const next = cb.checked ? [...new Set([...cur, b])].sort((x, y) => x - y) : cur.filter((x) => x !== b);
                this.set(P('banks'), next.length ? next : undefined);
            });
            checks.push(el('label', { class: 'check' }, cb, String(b), el('span', { class: 'swatch', style: `width:10px;height:10px;background:${hueCss(this.bankHue(b - 1))}` })));
        }

        body.append(
            el('div', { class: 'grid' },
                this.text('Name', P('name'), { placeholder: 'used in error messages' }),
                this.selector('Controls', P('controls'), { placeholder: 'knob1-16, fader1, pedal1-2', title: 'Knobs, faders, pedals. A list: "knob1-4, knob9-12"' }),
                this.selector('Pads', P('pads'), { placeholder: 'pad1-16', title: 'Pads. A group needs controls, pads or both.' })),
            el('div', { class: 'field wide', style: 'margin-top:8px' }, el('span', {}, 'Only in banks ', el('span', { class: 'muted', text: '(none ticked: all banks)' })), el('div', { class: 'bank-checks' }, checks)),

            el('h4', { text: 'MIDI' }),
            el('div', { class: 'grid' },
                this.select('Send', P('send', 'type'), [['', '(unchanged)'], ['cc', 'CC'], ['note', 'Note'], ['none', 'none (silence)']], {
                    onchange: (v) => { if (v && getPath(this.doc, P('send', 'first')) === undefined) { setPath(this.doc, P('send', 'first'), v === 'note' ? 36 : 16); this.commit({ rerender: true }); } else if (!v) { setPath(this.doc, P('send'), undefined); this.commit({ rerender: true }); } },
                }),
                this.num('First number', P('send', 'first'), { min: 0, max: 127, int: true, title: 'MIDI number of the first member; the others count up. Controls are numbered first, then pads.' }),
                this.num('Bank offset', P('send', 'bank_offset'), { min: 0, max: 127, int: true, def: 0, title: 'Added once per bank' }),
                this.num('Channel', P('send', 'channel'), { min: 1, max: 16, int: true, title: 'Default: the top-level MIDI channel' }),
                this.bool('Shared', P('shared'), { title: 'One value for all banks, same MIDI number in each (bank_offset ignored)' })),

            el('h4', { text: 'Controls' }),
            el('div', { class: 'grid' },
                this.select('Pickup', P('pickup'), [['', '(unchanged)'], ['pickup', 'pickup'], ['jump', 'jump']], { title: 'pickup: after a bank change the control sends nothing until moved to its stored value' }),
                this.bool('Invert', P('invert'))),

            el('h4', { text: 'Pads' }),
            el('div', { class: 'grid' },
                this.select('Action', P('action'), [['', '(unchanged)'], ['none', 'none'], ['momentary', 'momentary'], ['toggle', 'toggle'], ['bank_select', 'bank_select'], ['bank_next', 'bank_next'], ['bank_prev', 'bank_prev']]),
                this.num('First bank', P('first_bank'), { min: 1, max: MAX_BANKS, int: true, def: 1, title: 'With bank_select: the bank the first pad selects' }),
                this.num('On value', P('on_value'), { min: 0, max: 127, int: true, def: 127 }),
                this.num('Off value', P('off_value'), { min: 0, max: 127, int: true, def: 0 })),

            el('h4', { text: 'Light' }),
            el('div', { class: 'grid' },
                this.select('Mode', P('led', 'mode'), [['', '(unchanged)'], ['off', 'off'], ['static', 'static'], ['level', 'level'], ['state', 'state'], ['midi', 'midi']]),
                this.hue('Hue', P('led', 'hue'), { allowBank: true, sat: () => { const s = getPath(this.doc, P('led', 'sat')); return typeof s === 'number' ? s : 1; } }),
                this.num('Saturation', P('led', 'sat'), { min: 0, max: 1, step: 0.05, def: 1 }),
                this.num('Max brightness', P('led', 'val'), { min: 0, max: 1, step: 0.05, def: 1 }),
                this.num('Floor', P('led', 'floor'), { min: 0, max: 1, step: 0.01, def: 0.04, title: 'level and state: brightness at zero / off' }),
                this.select('Effect', P('led', 'effect'), [['', '(unchanged)'], ['none', 'none'], ['blink', 'blink'], ['fade', 'fade']]),
                this.num('Period ms', P('led', 'period_ms'), { min: 20, max: 60000, int: true, def: 500 }),
                this.text('Source', P('led', 'source'), { placeholder: 'e.g. fader1', title: 'level: follow this control instead of the one above the pad' })),
            el('p', { class: 'hint-line', text: 'On a group with controls, the light settings apply to the pad under each control.' }),
        );
        const extra = Object.keys(g).filter((k) => !KNOWN_GROUP_KEYS.has(k));
        if (extra.length) body.append(el('div', { class: 'extra-keys', text: `Other keys kept as they are: ${extra.join(', ')}` }));
        return card;
    }

    // ---------------------------------------------------------------- list edits
    moveItem(path, i, dir) {
        const list = getPath(this.doc, path);
        const j = i + dir;
        if (!Array.isArray(list) || j < 0 || j >= list.length) return;
        [list[i], list[j]] = [list[j], list[i]];
        if (path[0] === 'groups') {
            const oi = this.open.has(i), oj = this.open.has(j);
            this.open.delete(i); this.open.delete(j);
            if (oi) this.open.add(j);
            if (oj) this.open.add(i);
        }
        this.commit({ rerender: true });
    }

    removeItem(path, i) {
        const list = getPath(this.doc, path);
        if (!Array.isArray(list)) return;
        list.splice(i, 1);
        if (path[0] === 'groups') this.open = new Set([...this.open].filter((k) => k !== i).map((k) => (k > i ? k - 1 : k)));
        if (!list.length && path[0] === 'banks') setPath(this.doc, path, undefined);
        this.commit({ rerender: true });
    }

    addGroup(g) {
        if (!Array.isArray(this.doc.groups)) setPath(this.doc, ['groups'], []);
        this.doc.groups.push(g);
        this.open.add(this.doc.groups.length - 1);
        this.commit({ rerender: true });
    }

    duplicateGroup(i) {
        const g = JSON.parse(JSON.stringify(this.doc.groups[i]));
        if (g.name) g.name += ' (copy)';
        this.doc.groups.splice(i + 1, 0, g);
        this.open = new Set([...this.open].map((k) => (k > i ? k + 1 : k)));
        this.open.add(i + 1);
        this.commit({ rerender: true });
    }
}

