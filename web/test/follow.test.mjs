// "Follow a connected board", without a board: a second copy of the firmware core plays the
// real board, its MIDI output is fed to the follower of the simulated device, and the two
// must end up in the same state (bank, stored values, pad states, LEDs).
//   node test/follow.test.mjs   (from web/; part of npm test)
// Also: the Web MIDI bridge in follow mode, with stand-in ports (no browser).
// Untested against real hardware.
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';
import { loadFirmware } from '../js/firmware.js';
import { BoardFollower } from '../js/follow.js';
import { MidiBridge, isBoardPortName, toBytes } from '../js/midi.js';

const here = dirname(fileURLToPath(import.meta.url));
const example = readFileSync(join(here, '..', '..', 'hardware', 'density-proto', 'board', 'config.json'), 'utf8');

let failures = 0;
function check(cond, what, detail = '') {
    console.log(`${cond ? 'ok  ' : 'FAIL'}  ${what}${!cond && detail ? `\n      ${detail}` : ''}`);
    if (!cond) failures++;
}

// A pair: `board` stands in for the real controller, `sim` is the simulated device that
// follows it. Both run the same config and are stepped together, 1 ms at a time.
async function pair(config, boardId = 'density_proto') {
    const board = await loadFirmware({}, boardId);
    const sim = await loadFirmware({}, boardId);
    const nA = board.hw.knobs + board.hw.faders + board.hw.pedals;
    for (const fw of [board, sim]) {
        for (let a = 0; a < nA; ++a) fw.setAnalog(a, 40);
        fw.boot(config);
    }
    const log = [];
    // The simulator's surface, minus the drawing: it drives the core directly. A tap is
    // held for 40 ms of simulated time, as the page does (MIN_PRESS_MS).
    const pendingRelease = [];
    const surface = {
        moveAnalog: (id, raw) => sim.setAnalog(id, raw),
        padDown: (id, down) => sim.setPad(id, down),
        tapPad: (id) => { sim.setPad(id, true); pendingRelease.push({ id, at: sim.millis() + 40 }); },
    };
    const follower = new BoardFollower(sim, surface);
    const p = {
        board, sim, follower, log, nA,
        // Step both by ms; whatever the board sends goes to the follower as it would arrive.
        run(ms) {
            for (let i = 0; i < ms; ++i) {
                board.step(1);
                for (const m of board.takeMidiOut()) log.push({ m, r: follower.handle(m) });
                sim.step(1);
                for (let k = pendingRelease.length - 1; k >= 0; --k) {
                    if (sim.millis() >= pendingRelease[k].at) { sim.setPad(pendingRelease[k].id, false); pendingRelease.splice(k, 1); }
                }
                sim.takeMidiOut();   // the simulated device's own MIDI goes nowhere
            }
        },
        sweep(a, to, ms = 200) {
            const from = board.getAnalog(a);
            for (let i = 1; i <= ms; ++i) { board.setAnalog(a, Math.trunc(from + ((to - from) * i) / ms)); p.run(1); }
            p.run(50);
        },
        tap(pad, ms = 30) { board.setPad(pad, true); p.run(ms); board.setPad(pad, false); p.run(ms); },
        // The same state: bank, every analog stored value (to one 7-bit step) and picked-up flag,
        // pad on states, LEDs (within 2 of 255).
        same(what) {
            const a = board.state(), b = sim.state();
            const diffs = [];
            if (a.bank !== b.bank) diffs.push(`bank ${a.bank} vs ${b.bank}`);
            a.analog.forEach((x, i) => {
                // The board's stored value is its exact position; MIDI carries 7 bits of it, so
                // the follower can only match it to within one 7-bit step.
                if (Math.abs(x.stored - b.analog[i].stored) > 1.01 / 127) diffs.push(`analog ${i} stored ${(x.stored * 127).toFixed(2)} vs ${(b.analog[i].stored * 127).toFixed(2)}`);
                if (x.picked !== b.analog[i].picked) diffs.push(`analog ${i} picked ${x.picked} vs ${b.analog[i].picked}`);
            });
            a.pads.forEach((x, i) => { if (x !== b.pads[i]) diffs.push(`pad ${i} on ${x} vs ${b.pads[i]}`); });
            const la = board.leds(), lb = sim.leds();
            for (let i = 0; i < la.length; ++i) if (Math.abs(la[i] - lb[i]) > 2) { diffs.push(`LED byte ${i}: ${la[i]} vs ${lb[i]}`); break; }
            check(diffs.length === 0, what, diffs.slice(0, 6).join('; '));
        },
    };
    p.run(1500);   // boot window and start-up rainbow on both
    return p;
}

// ---------------------------------------------------------------- the example config, prototype
{
    const p = await pair(example);
    check(p.board.state().bootAnim === false && p.sim.state().bootAnim === false, 'both past the start-up rainbow');
    p.same('start: same state');

    p.sweep(2, 4055);   // knob 3 -> CC 18
    const k3 = p.log.filter((x) => x.m.type === 'cc' && x.m.number === 18);
    check(k3.length > 0 && k3.every((x) => x.r.ok && x.r.name === 'knob3' && x.r.op === 'move'), 'board knob 3 (CC 18) moves the simulated knob 3', JSON.stringify(k3.slice(-1)));
    check(Math.abs(p.sim.getAnalog(2) - 4055) <= 1, 'simulated knob 3 ends at the board\'s position', String(p.sim.getAnalog(2)));
    p.same('after knob 3: same state (stored value, LED level)');

    p.sweep(16, 3000);   // fader: shared CC 7
    p.same('after the fader (shared CC 7)');

    p.tap(0);            // pad 1: toggle note 36 on
    check(p.sim.state().pads[0] === 1, 'board pad 1 toggle on -> simulated pad 1 on');
    p.tap(0);            // and off again
    check(p.sim.state().pads[0] === 0, 'board pad 1 toggle off -> simulated pad 1 off');
    p.same('after toggling pad 1 twice');

    // Bank pads in the example have no "send": the board changes bank silently ...
    p.tap(17);
    check(p.board.state().bank === 1 && p.sim.state().bank === 0, 'a bank pad without send is not seen (board bank 2, simulator still bank 1)');
    // ... until a control sends an address that only bank 2 has: knob 5 in bank 2 is CC 36.
    p.log.length = 0;
    p.board.setAnalog(4, 40);
    p.sweep(4, 2000);
    check(p.log.length > 0 && p.log[0].r.bankSwitched === 1, 'CC 36 (knob 5, bank 2 only) switches the simulator to bank 2', JSON.stringify(p.log[0]));
    p.same('after following into bank 2');

    // Pedal: plug-in is implied by its first message.
    p.sweep(17, 3000);
    p.same('after pedal 1');

    // Synthetic messages the board could not have sent from this config.
    const r1 = p.follower.handle({ type: 'cc', channel: 9, number: 99, value: 5 });
    check(!r1.ok && /no control or pad/.test(r1.why), 'unknown address is not followed, with a reason', JSON.stringify(r1));
    const r2 = p.follower.handle({ type: 'note', channel: 1, number: 36 + 16, value: 127 });   // pad 1 in bank 2
    check(r2.ok && r2.name === 'pad1' && r2.op === 'tap', 'note 52 (pad 1 in bank 2) taps simulated pad 1', JSON.stringify(r2));
}

// ---------------------------------------------------------------- momentary pads, bank pads with send, a clash
{
    const cfg = JSON.stringify({
        banks: [{ name: 'A' }, { name: 'B' }],
        groups: [
            { controls: 'knob1-16', send: { type: 'cc', first: 16, bank_offset: 16 } },
            { pads: 'pad1-4', action: 'momentary', send: { type: 'note', first: 60, bank_offset: 4 } },
            { pads: 'pad17-18', action: 'bank_select', send: { type: 'cc', first: 100 } },
            { controls: 'fader1', send: { type: 'cc', first: 20 } },   // same as knob5 in bank 1: a clash
        ],
    });
    const p = await pair(cfg);
    const v = p.sim.validate(cfg);
    check(v.ok && v.warnings.length > 0, 'test config loads, with a clash warning', JSON.stringify(v));

    // Hold momentary pad 1 (note 60) ...
    p.board.setPad(0, true); p.run(30);
    check(p.sim.state().pads[0] === 1, 'board holds pad 1 (note 60 on) -> simulated pad 1 held');
    // ... change bank with pad 18, which sends CC 101 ...
    p.tap(17);
    check(p.board.state().bank === 1 && p.sim.state().bank === 1, 'bank pad with send (CC 101) -> simulator follows to bank 2');
    // ... and let go: the board sends note 60 off (bank 1's address) while in bank 2.
    p.board.setPad(0, false); p.run(30);
    check(p.sim.state().pads[0] === 0 && p.sim.state().bank === 1, 'pad 1 released in bank 2 on its bank 1 address; simulator stays in bank 2');
    p.same('after hold, bank change, release');

    // A clash in the current bank is skipped, with the reason.
    p.tap(16);   // back to bank 1
    const r = p.follower.handle({ type: 'cc', channel: 1, number: 20, value: 64 });
    check(!r.ok && /ambiguous/.test(r.why) && /knob5/.test(r.why) && /fader1/.test(r.why), 'CC 20 (knob 5 and fader 1 in bank 1) is ambiguous', JSON.stringify(r));
}

// ---------------------------------------------------------------- Large B3, its starter config
{
    const b3 = readFileSync(join(here, '..', 'boards', 'large_b3.config.json'), 'utf8');
    const p = await pair(b3, 'density_large_b3');
    p.board.setAnalog(p.nA - 2, 0); p.board.setAnalog(p.nA - 1, 0);
    p.sim.setAnalog(p.nA - 2, 0); p.sim.setAnalog(p.nA - 1, 0);
    p.run(400);
    p.sweep(27, 4055);         // knob 28
    p.sweep(28 + 12, 3000);    // fader 13
    p.tap(95);                 // pad 96 toggle
    p.same('Large B3: knob 28, fader 13, pad 96 followed');
}

// ---------------------------------------------------------------- the Web MIDI bridge in follow mode
{
    const select = () => ({ value: '', options: [], innerHTML: '', append(o) { this.options.push(o); }, addEventListener() {} });
    globalThis.Option = class { constructor(text, value) { this.text = text; this.value = value; } };
    const sent = [];
    const outPort = { id: 'o1', name: 'IAC Bus 1', send: (b) => sent.push(b) };
    const daw = { id: 'i1', name: 'IAC Bus 1', onmidimessage: null };
    const boardPort = { id: 'i2', name: 'Density', onmidimessage: null };
    const access = { inputs: new Map([['i1', daw], ['i2', boardPort]]), outputs: new Map([['o1', outPort]]), onstatechange: null };
    const nav = { requestMIDIAccess: async () => access };
    const fromHost = [], fromBoard = [];
    let status = '';
    const outSel = select(), inSel = select();
    const br = new MidiBridge({ outSelect: outSel, inSelect: inSel, nav,
        onMessage: (m) => fromHost.push(m), onBoardMessage: (m) => fromBoard.push(m), onStatus: (s) => { status = s; } });
    check(isBoardPortName('Density') && isBoardPortName('Density virtual-cable') && isBoardPortName('density MIDI 1') && !isBoardPortName('IAC Bus 1'),
          'board port names are recognised');
    await br.enable('follow');
    check(inSel.value === 'i2' && br.in === boardPort, 'follow mode pre-selects the port named Density', inSel.value);
    check(/Following Density/.test(status), 'status says it is following', status);
    outSel.value = 'o1';
    br.pick();
    br.send({ type: 'cc', channel: 1, number: 7, value: 64 });
    check(sent.length === 0 && br.out === null, 'follow mode sends nothing to any output, even with one chosen');
    boardPort.onmidimessage({ data: Uint8Array.from(toBytes({ type: 'cc', channel: 1, number: 18, value: 99 })) });
    check(fromBoard.length === 1 && fromBoard[0].number === 18 && fromHost.length === 0, 'board messages go to the follower, not to the simulated device as host MIDI');
    check(daw.onmidimessage === null, 'the DAW port is not listened to while following');

    br.disable();
    await br.enable('mirror');
    inSel.value = 'i1'; outSel.value = 'o1'; br.pick();
    br.send({ type: 'cc', channel: 1, number: 7, value: 64 });
    check(sent.length === 1 && boardPort.onmidimessage === null, 'mirror mode sends again and stops listening to the board');
}

console.log(failures ? `\n${failures} check(s) FAILED` : '\nall checks passed');
process.exit(failures ? 1 : 0);
