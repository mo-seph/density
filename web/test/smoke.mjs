// Smoke test for the WebAssembly build of the firmware core.
//   node test/smoke.mjs        (from web/; part of npm test)
// Mirrors parts of firmware/test/test_app/test_app.cpp (test_example_config_end_to_end and
// test_bad_config_reports_error) through the JavaScript API the page uses.
import { readFileSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';
import { loadFirmware } from '../js/firmware.js';
import { parseJsonc, formatJson, hasComments } from '../js/jsonc.js';

const here = dirname(fileURLToPath(import.meta.url));
const repo = join(here, '..', '..');
const example = readFileSync(join(repo, 'hardware', 'density-proto', 'board', 'config.json'), 'utf8');

let failures = 0;
function check(cond, what, detail = '') {
    console.log(`${cond ? 'ok  ' : 'FAIL'}  ${what}${!cond && detail ? `\n      ${detail}` : ''}`);
    if (!cond) failures++;
}

const fw = await loadFirmware();
const run = (ms) => fw.step(ms);
// Move a control smoothly, one step per ms, then pause 50 ms (sweep() in test_app.cpp).
function sweep(a, to, ms = 200) {
    const from = fw.getAnalog(a);
    for (let i = 1; i <= ms; ++i) { fw.setAnalog(a, Math.trunc(from + ((to - from) * i) / ms)); run(1); }
    run(50);
}
const lastSent = (msgs, type, number) => [...msgs].reverse().find((m) => m.type === type && m.number === number);

// ---- the page's copies of the board definitions must equal their sources in hardware/*/board/
const sync = spawnSync('bash', [join(here, '..', 'sync-boards.sh'), '--check'], { encoding: 'utf8' });
check(sync.status === 0, 'web/boards/ copies equal hardware/*/board/ (else run web/sync-boards.sh)', (sync.stderr || sync.error || '').toString().trim());

// ---- hardware
check(fw.hw.knobs === 16 && fw.hw.pads === 20 && fw.hw.pedals === 2 && fw.hw.displays === 2,
      'hardware info is the prototype', JSON.stringify(fw.hw));

// ---- validation of the example
const v = fw.validate(example);
check(v.ok && v.error === '', 'hardware/density-proto/board/config.json validates', v.error);
check(Array.isArray(v.warnings), `warnings list returned (${v.warnings.length})`, JSON.stringify(v.warnings));

// ---- boot the example: everything at minimum, pedals unplugged
for (let a = 0; a < 19; ++a) fw.setAnalog(a, 40);
fw.setAnalog(17, 0); fw.setAnalog(18, 0);
fw.boot(example);
check(fw.message() === '', 'example boots with no error', fw.message());
const log = fw.takeLog();
check(log.some((l) => l === 'config loaded: Density proto'), 'log says config loaded', log.join(' | '));
check(fw.state().banks.length === 4, 'four banks');

// start-up rainbow: dark in the boot window, then lit, then over within 1.4 s
check(fw.state().bootAnim === true, 'start-up rainbow pending after boot');
run(20);
check(fw.leds().every((x) => x === 0), 'nothing lit in the boot window');
run(500);
check(fw.state().bootAnim === true && fw.leds().some((x) => x > 0), 'rainbow running half a second in');
run(900);
check(fw.state().bootAnim === false, 'rainbow over after 1.4 s');
check(fw.takeMidiOut().length === 0, 'idle: nothing sent');

// knob 3 (id 2) up to full: CC 18 = 127 on channel 1
sweep(2, 4055);
let out = fw.takeMidiOut();
let m = lastSent(out, 'cc', 18);
check(m && m.value === 127 && m.channel === 1, 'knob 3 sends CC 18 = 127 on channel 1', JSON.stringify(out.slice(-3)));

const leds = fw.leds();
check(leds[2 * 3 + 1] > 60 && leds[2 * 3 + 1] > leds[2 * 3] && leds[2 * 3 + 1] > leds[2 * 3 + 2],
      'pad 3 LED is lit green', Array.from(leds.slice(6, 9)).join(','));

// pad 18 (id 17) selects bank 2
fw.setPad(17, true); run(30);
fw.setPad(17, false); run(30);
check(fw.state().bank === 1, 'pad 18 selects bank 2', JSON.stringify(fw.state().bank));
check(fw.takeMidiOut().length === 0, 'a bank change alone sends nothing');
const st = fw.state().analog[2];
check(!st.picked && st.dir === -1, 'knob 3 waits for pickup in bank 2 (turn down)', JSON.stringify(st));

// host changes knob 5 (CC 20) in bank 2 = CC 36
fw.midiIn('cc', 1, 36, 100); run(20);
check(Math.abs(fw.state().analog[4].stored - 100 / 127) < 0.01, 'MIDI in CC 36 sets knob 5 stored value');

// displays were drawn
const fb = fw.framebuffer(0);
let lit = 0; for (const p of fb) lit += p;
check(fw.flushes(0) > 0 && lit > 50, `display 0 flushed with ${lit} pixels lit`);
const fb1 = fw.framebuffer(1);
let lit1 = 0; for (const p of fb1) lit1 += p;
check(fw.flushes(1) > 0 && lit1 > 20, `display 1 flushed with ${lit1} pixels lit`);

// encoder: turn to the next page
const page0 = fw.state().page;
fw.turnEncoder(1); run(20);
check(fw.state().page === (page0 + 1) % 5, 'encoder turn moves to the next page');

// files survive a reboot; /cal.json is read at boot
fw.writeFile('/cal.json', '{"pedals":[[500,3000],[0,0]]}');
fw.boot();
check(fw.message() === '' && fw.readFile('/config.json') === example, 'reboot keeps /config.json');
check(fw.readFile('/nope') === null, 'missing file reads as null');
fw.removeFile('/cal.json');

// the Settings page (page 4) writes /settings.json, which survives a reboot like /cal.json
{
    const press = () => { fw.setEncoderPressed(true); run(30); fw.setEncoderPressed(false); run(30); };
    while (fw.state().page !== 3) { fw.turnEncoder(1); run(20); }
    press();           // open the page
    press();           // Pickup: on -> off
    check(fw.state().editing && fw.readFile('/settings.json') === '{"pickup_enabled":false}\n',
          'Settings page: Pickup off is saved to /settings.json', fw.readFile('/settings.json'));
    fw.boot();
    check(fw.readFile('/settings.json') === '{"pickup_enabled":false}\n', 'reboot keeps /settings.json');
    while (fw.state().page !== 3) { fw.turnEncoder(1); run(20); }
    press();
    fw.turnEncoder(2); run(20);
    press(); press();  // Reset to config, confirmed
    check(fw.readFile('/settings.json') === null, 'Reset to config removes /settings.json');
    fw.boot();
}

// ---- broken configs
const broken = '{ "banks": [ { "name": 3 ';
const bv = fw.validate(broken);
check(!bv.ok && /not valid JSON/.test(bv.error) && /never closed/.test(bv.error),
      'broken JSON is refused with the loader\'s message', bv.error);
fw.boot(broken);
check(fw.message() === bv.error, 'device shows the same message after booting it', fw.message());
fw.takeLog();

const trailing = '{\n  "name": "x",\n  "banks": [\n    { "name": "A" },\n  ]\n}\n';
const tv = fw.validate(trailing);
check(!tv.ok && tv.line === 4 && /trailing comma/.test(tv.error), 'trailing comma reported on line 4', `${tv.line}: ${tv.error}`);

const range = '{"banks":[{},{},{},{}],"groups":[{"name":"knob buttons","pads":"pad1-16","action":"toggle","send":{"type":"note","first":100,"bank_offset":16}}]}';
const rv = fw.validate(range);
check(!rv.ok && rv.error.includes('pad16 in bank 4 would be 163'), 'range error names the pad', rv.error);

const unknown = '{"groups":[{"name":"g","controls":"knob1","sned":{}}]}';
const uv = fw.validate(unknown);
check(!uv.ok && uv.error.includes("unknown") && uv.error.includes('sned'), 'unknown key is refused', uv.error);

const clash = '{"groups":[{"controls":"knob1-2","send":{"type":"cc","first":7}},{"controls":"fader1","send":{"type":"cc","first":7}}]}';
const cv = fw.validate(clash);
check(cv.ok && cv.warnings.length > 0 && /both send CC 7/.test(cv.warnings[0]), 'clash gives a warning', JSON.stringify(cv.warnings));

// a config large enough to overflow the C stack if it were passed on it
// (ArduinoJson, on the board too, refuses a single string over 65535 bytes, so use several.)
const big = JSON.stringify({ _a: 'x'.repeat(30000), _b: 'y'.repeat(30000), name: 'big' });
const bigv = fw.validate(big);
check(bigv.ok && bigv.name === 'big', '60 KB config passes through the API', bigv.error);

// ---- the editor's JSON round trip (comments stripped, text rewritten) stays valid
const withNotes = example.replace('"name": "knobs",', '"name": "knobs", "_why": "kept", // note\n');
const p = parseJsonc(withNotes);
check(p.ok && hasComments(withNotes) && !hasComments(example), 'comment-aware parse of the example');
const rewritten = formatJson(p.value);
const rv2 = fw.validate(rewritten);
check(rv2.ok && rewritten.includes('"_why": "kept"'), 'form-rewritten config keeps unknown keys and still validates', rv2.error);

// ---- Large B3: the same wasm, told at start-up which board it is
{
    const b3text = readFileSync(join(here, '..', 'boards', 'large_b3.config.json'), 'utf8');
    const layout = JSON.parse(readFileSync(join(here, '..', 'boards', 'large_b3.json'), 'utf8'));

    const fb3 = await loadFirmware({}, 'density_large_b3');
    const hw = fb3.hw;
    check(hw.id === 'density_large_b3' && hw.knobs === 28 && hw.faders === 13 && hw.pedals === 2 && hw.pads === 115
          && hw.litPads === 108 && hw.encoders === 5 && hw.displays === 4, 'hardware info is Large B3', JSON.stringify(hw));
    check(layout.knobs.length === hw.knobs && layout.faders.length === hw.faders && layout.pedals.length === hw.pedals
          && layout.pads.length === hw.pads && layout.encoders.length === hw.encoders && layout.displays.length === hw.displays
          && layout.pads.filter((p) => p.led).length === hw.litPads, 'layout file matches the core\'s counts');
    const padUnderOk = hw.padUnder.every((p, a) => {
        if (a >= hw.knobs) return p === null;
        const k = layout.knobs[a];
        return (k.pad ?? null) === (p === null ? null : p + 1);
    });
    check(padUnderOk, 'layout knob -> pad pairs equal the core\'s padUnder');
    check(fb3.boards().map((b) => b.id).join() === 'density_proto,density_large_b3', 'the build knows both boards');
    check(fw.hw.id === 'density_proto', 'a second instance does not change the first (prototype)');

    const vb = fb3.validate(b3text);
    check(vb.ok && vb.warnings.length === 0, `B3 starter config validates with no clashes (${vb.warnings.length} warnings)`, vb.error + JSON.stringify(vb.warnings));
    const vp = fw.validate(b3text);
    check(!vp.ok && /this board has 1 fader/.test(vp.error), 'B3 config is refused on the prototype', vp.error);

    const nA = hw.knobs + hw.faders + hw.pedals;
    for (let a = 0; a < nA; ++a) fb3.setAnalog(a, 40);
    fb3.setAnalog(nA - 2, 0); fb3.setAnalog(nA - 1, 0);   // pedals unplugged
    fb3.boot(b3text);
    check(fb3.message() === '', 'B3 boots its starter config', fb3.message());
    const run3 = (ms) => fb3.step(ms);
    run3(1500);   // past the start-up rainbow
    check(fb3.state().bootAnim === false, 'B3 start-up rainbow over after 1.5 s');
    check(fb3.takeMidiOut().length === 0, 'B3 idle: nothing sent');
    const sweep3 = (a, to, ms = 200) => {
        const from = fb3.getAnalog(a);
        for (let i = 1; i <= ms; ++i) { fb3.setAnalog(a, Math.trunc(from + ((to - from) * i) / ms)); run3(1); }
        run3(50);
    };

    // knob 28 (id 27): return 4 block row 4 -> channel 2 CC 16 + 19 = 35 in bank 1; its pad (80, id 79) shows the level
    sweep3(27, 4055);
    let o3 = fb3.takeMidiOut();
    let m3 = [...o3].reverse().find((x) => x.type === 'cc' && x.number === 35);
    check(m3 && m3.channel === 2 && m3.value === 127, 'knob 28 sends ch2 CC 35 = 127', JSON.stringify(o3.slice(-3)));
    const l3 = fb3.leds();
    check(l3[79 * 3 + 1] > 60 && l3[79 * 3 + 1] > l3[79 * 3] && l3[79 * 3 + 1] > l3[79 * 3 + 2], 'pad 80 LED (under knob 28) is lit green',
          Array.from(l3.slice(79 * 3, 79 * 3 + 3)).join(','));

    // fader 13 (master, id 28 + 12 = 40): ch2 CC 104
    sweep3(28 + 12, 4055);
    o3 = fb3.takeMidiOut();
    m3 = [...o3].reverse().find((x) => x.type === 'cc' && x.number === 104);
    check(m3 && m3.channel === 2 && m3.value === 127, 'fader 13 (master) sends ch2 CC 104 = 127', JSON.stringify(o3.slice(-3)));

    // pad 96 (id 95, master bank row 8 B): toggle ch3 note 51, LED goes bright
    const before = fb3.leds().slice(95 * 3, 95 * 3 + 3);
    fb3.setPad(95, true); run3(30); fb3.setPad(95, false); run3(30);
    o3 = fb3.takeMidiOut();
    m3 = o3.find((x) => x.type === 'note' && x.number === 51);
    check(m3 && m3.channel === 3 && m3.value === 127, 'pad 96 toggles ch3 note 51 on', JSON.stringify(o3));
    const after = fb3.leds().slice(95 * 3, 95 * 3 + 3);
    check(after[0] + after[1] + after[2] > 3 * (before[0] + before[1] + before[2]) && after[0] > 60, 'pad 96 LED lights up (state)',
          `${Array.from(before)} -> ${Array.from(after)}`);

    // pad 100 (id 99) selects bank 4; pad 108 (id 107) bank next wraps or stops
    fb3.setPad(99, true); run3(30); fb3.setPad(99, false); run3(30);
    check(fb3.state().bank === 3, 'pad 100 selects bank 4');
    // pad 115 (id 114, master shift, no light) sends ch3 CC 26
    fb3.takeMidiOut();
    fb3.setPad(114, true); run3(30); fb3.setPad(114, false); run3(30);
    o3 = fb3.takeMidiOut();
    check(o3.some((x) => x.type === 'cc' && x.channel === 3 && x.number === 26 && x.value === 127), 'pad 115 (no light) sends ch3 CC 26', JSON.stringify(o3));

    // UI: encoder 1 turns pages; encoders 2-5 are read by nothing and harmless; displays 3 and 4 stay blank
    const pg = fb3.state().page;
    for (let e = 1; e < 5; ++e) { fb3.turnEncoder(3, e); fb3.setEncoderPressed(true, e); run3(700); fb3.setEncoderPressed(false, e); run3(30); }
    check(fb3.state().page === pg && !fb3.state().editing, 'encoders 2-5 do not change the UI');
    fb3.turnEncoder(1, 0); run3(20);
    check(fb3.state().page === (pg + 1) % 5, 'encoder 1 moves to the next page');
    check(fb3.flushes(0) > 0 && fb3.flushes(1) > 0 && fb3.flushes(2) === 0 && fb3.flushes(3) === 0, 'displays 1-2 drawn, 3-4 left blank',
          [0, 1, 2, 3].map((i) => fb3.flushes(i)).join(','));

    // loader limits: one group per control and per pad (158 groups), 8 banks, every number distinct per channel
    const groups = [];
    for (let a = 0; a < 28; ++a) groups.push({ controls: `knob${a + 1}`, send: { type: 'cc', first: a, bank_offset: 0, channel: 1 + (a % 16) } });
    for (let p = 0; p < 115; ++p) groups.push({ pads: `pad${p + 1}`, action: 'toggle', send: { type: 'note', first: p, channel: 16 } });
    for (let f = 0; f < 13; ++f) groups.push({ controls: `fader${f + 1}`, shared: true, send: { type: 'cc', first: 100 + f, channel: 16 } });
    groups.push({ controls: 'pedal1-2', send: { type: 'cc', first: 120, channel: 16 } });
    const many = JSON.stringify({ banks: Array.from({ length: 8 }, (_, i) => ({ name: `B${i + 1}` })), groups }, null, 2);
    const mv = fb3.validate(many);
    check(mv.ok, `${groups.length} groups, 8 banks, ${(many.length / 1024).toFixed(0)} KB: loads`, mv.error);
}

console.log(failures ? `\n${failures} check(s) FAILED` : '\nall checks passed');
process.exit(failures ? 1 : 0);
