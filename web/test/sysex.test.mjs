// Names from Live (LIVE_SYSEX.md) in the simulator: the wasm Hal's SysEx path, the shared
// protocol examples through the firmware's own decoder, the test-label calls the page uses,
// and the Web MIDI bridge passing SysEx in mirror mode (and carrying on without it if refused).
//   node test/sysex.test.mjs        (from web/; part of npm test)
// Set SHOW=1 to print display 2 as text.
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';
import { loadFirmware } from '../js/firmware.js';
import { MidiBridge } from '../js/midi.js';

const here = dirname(fileURLToPath(import.meta.url));
const repo = join(here, '..', '..');
const fwDir = join(repo, 'firmware');
// These checks look at display 2, so a temporary "live_display": 1 in the file is set back.
const liveConfig = readFileSync(join(repo, 'hardware', 'density-proto', 'board', 'config.live.json'), 'utf8').replace(/"live_display":\s*1/, '"live_display": 2');
const examples = JSON.parse(readFileSync(join(fwDir, 'test', 'live_sysex_examples.json'), 'utf8'));
const hex = (s) => s.trim().split(/\s+/).map((x) => parseInt(x, 16));

let failures = 0;
function check(cond, what, detail = '') {
    console.log(`${cond ? 'ok  ' : 'FAIL'}  ${what}${!cond && detail ? `\n      ${detail}` : ''}`);
    if (!cond) failures++;
}

// Display i as text: '#' lit, ' ' dark, one line per pixel row.
export function screen(fw, i) {
    const fb = fw.framebuffer(i), w = fw.hw.displayWidth, h = fw.hw.displayHeight;
    const rows = [];
    for (let y = 0; y < h; ++y) {
        let r = '';
        for (let x = 0; x < w; ++x) r += fb[y * w + x] ? '#' : ' ';
        rows.push(r.replace(/\s+$/, ''));
    }
    return rows.join('\n');
}
const lit = (fw, i) => fw.framebuffer(i).reduce((a, b) => a + b, 0);

const fw = await loadFirmware();
for (let a = 0; a < 19; ++a) fw.setAnalog(a, 2000);
fw.setAnalog(17, 0); fw.setAnalog(18, 0);
fw.boot(liveConfig);
fw.step(200);

// ---- hello
const out = fw.takeSysExOut();
check(out.length === 1, 'the device says hello once at start-up', JSON.stringify(out));
const hello = out.length ? fw.describeSysEx(out[0]) : {};
check(hello.ok && hello.command === 'hello' && hello.name_chars === 10, 'it is a HELLO asking for 10-character names', JSON.stringify(hello));
const helloEx = examples.examples.find((e) => e.message.command === 'hello');
check(out.length && JSON.stringify(out[0]) === JSON.stringify(hex(helloEx.bytes)), 'its bytes are the shared example\'s');
let live = fw.live();
check(live.enabled && !live.heard && !live.active, 'no names yet: display 2 as before', JSON.stringify(live));

// ---- the shared examples through the firmware's decoder
for (const ex of examples.examples) {
    const d = fw.describeSysEx(hex(ex.bytes));
    const m = ex.message;
    const same = d.ours && d.ok && d.command === m.command &&
        Object.entries(m).every(([k, v]) => k === 'command' || d[k] === v);
    check(same, `decodes: ${ex.name}`, JSON.stringify(d));
}
for (const ex of examples.rejected) {
    const d = fw.describeSysEx(hex(ex.bytes));
    check(!d.ok, `ignores: ${ex.name}`, JSON.stringify(d));
}

// ---- names arrive: as one stream cut into 3-byte pieces with clock bytes between them
const before = screen(fw, 1);
let stream = [];
const add = (bytes) => { stream = stream.concat(bytes); };
const label = (bank, kind, index, group, text) => ({ bank, kind, index, group, text });
const names = [
    label(0, 'title', 0, 127, 'FX'),
    label(0, 'group', 0, 127, 'Reverb'), label(0, 'group', 1, 127, 'Echo'),
    label(0, 'group', 2, 127, 'Glue Cmprs'), label(0, 'group', 3, 127, 'Hybrid Rvrb'),
    label(0, 'control', 5, 1, 'Feedback'),
];
// The page's test call encodes (firmware code) and sends; keep the bytes, then clear, so the
// stream below has to do the work again.
for (const n of names) add(fw.testLabel(n.bank, n.kind, n.index, n.group, n.text));
fw.testClear();
fw.step(20);
check(!fw.live().active, 'cleared again');
const pieces = [];
for (let i = 0; i < stream.length; i += 3) pieces.push(stream.slice(i, i + 3), [0xf8]);
for (const p of pieces) fw.sysexIn(p);
fw.step(200);
live = fw.live();
check(live.heard && live.active && live.shown === -1, 'names in pieces with clock bytes between: display 2 shows them', JSON.stringify(live));
const names1 = screen(fw, 1);
check(names1 !== before && lit(fw, 1) > 200, 'display 2 changed to the names');
if (process.env.SHOW) console.log(`\n--- display 2, bank FX, idle ---\n${names1}\n`);

// ---- a knob moves: its name and value
fw.testValue(0, 5, '35 %');
for (let i = 1; i <= 100; ++i) { fw.setAnalog(5, 2000 + 15 * i); fw.step(1); }
fw.step(60);
live = fw.live();
check(live.shown === 5, 'turning knob 6 shows it on display 2', JSON.stringify(live));
const moved = screen(fw, 1);
check(moved !== names1, 'display 2 changed to the knob');
if (process.env.SHOW) console.log(`--- display 2, knob 6 turned ---\n${moved}\n`);
fw.step(2500);
check(fw.live().shown === -1 && screen(fw, 1) === names1, 'back to the names after it stops');

// ---- a bank without names behaves as before; oversize and foreign SysEx change nothing
fw.setBank(3);
fw.step(100);
check(!fw.live().active, 'bank 4 has no names: display 2 as before');
const big = [0xf0, 0x7d, 0x44, 0x6e, 1, 1, 3, 0, 0, 127, ...new Array(80).fill(0x41), 0xf7];
fw.sysexIn(big);
fw.sysexIn([0xf0, 0x7e, 0x7f, 0x06, 0x01, 0xf7]);
fw.step(20);
check(!fw.live().active && fw.live().dropped === 1, 'an over-long message is dropped, a foreign one ignored', JSON.stringify(fw.live()));
fw.setBank(0);

// ---- switched off in the config
fw.boot(liveConfig.replace('{', '{ "live_labels": false,'));
fw.step(3000);
check(fw.takeSysExOut().length === 0, '"live_labels": false: no hello');
fw.testLabel(0, 'group', 0, 127, 'Reverb');
fw.step(100);
check(!fw.live().active, '"live_labels": false: names ignored');

// ---------------------------------------------------------------- the Web MIDI bridge
function bridge(grantSysex) {
    const select = () => ({ value: '', options: [], innerHTML: '', append(o) { this.options.push(o); }, addEventListener() {} });
    globalThis.Option = class { constructor(text, value) { this.text = text; this.value = value; } };
    const sent = [];
    const outPort = { id: 'o1', name: 'Density to Live', send: (b) => sent.push(Array.from(b)) };
    const inPort = { id: 'i1', name: 'Live to Density', onmidimessage: null };
    const access = { inputs: new Map([['i1', inPort]]), outputs: new Map([['o1', outPort]]), onstatechange: null };
    const asked = [];
    const nav = {
        requestMIDIAccess: async (opts) => {
            asked.push(!!opts.sysex);
            if (opts.sysex && !grantSysex) throw new Error('SecurityError: SysEx refused');
            return access;
        },
    };
    const st = { sent, inPort, asked, channel: [], sysex: [], status: '' };
    const outSel = select(), inSel = select();
    st.br = new MidiBridge({ outSelect: outSel, inSelect: inSel, nav,
        onMessage: (m) => st.channel.push(m), onSysEx: (b) => st.sysex.push(Array.from(b)),
        onStatus: (s) => { st.status = s; } });
    st.connect = async () => { await st.br.enable('mirror'); outSel.value = 'o1'; inSel.value = 'i1'; st.br.pick(); };
    return st;
}
{
    const b = bridge(true);
    await b.connect();
    check(b.asked[0] === true && b.br.sysex, 'mirror asks for SysEx and gets it');
    b.inPort.onmidimessage({ data: Uint8Array.from(hex(examples.examples[1].bytes)) });
    b.inPort.onmidimessage({ data: Uint8Array.from([0xb0, 16, 64]) });
    check(b.sysex.length === 1 && b.channel.length === 1, 'SysEx from Live goes to onSysEx, CCs as before');
    check(b.br.sendSysEx(hex(helloEx.bytes)) && b.sent.length === 1 && b.sent[0][0] === 0xf0, 'the device\'s hello goes out');
    check(/SysEx on/.test(b.status), 'status says SysEx is on', b.status);
}
{
    const b = bridge(false);
    await b.connect();
    check(!b.br.sysex && b.br.enabled, 'SysEx refused: mirroring still on');
    check(/SysEx refused/.test(b.status), 'status says names are off', b.status);
    b.br.send({ type: 'cc', channel: 1, number: 16, value: 5 });
    check(b.sent.length === 1, 'CCs still go out');
    check(!b.br.sendSysEx(hex(helloEx.bytes)) && b.sent.length === 1, 'no SysEx goes out');
    b.inPort.onmidimessage({ data: Uint8Array.from(hex(examples.examples[1].bytes)) });
    check(b.sysex.length === 0, 'and none comes in');
    await b.br.enable('mirror');
    check(b.asked.filter((x) => x).length === 1, 'not asked again until the page reloads');
}

console.log(failures ? `\n${failures} check(s) FAILED` : '\nall checks passed');
process.exit(failures ? 1 : 0);
