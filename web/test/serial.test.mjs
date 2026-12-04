// Tests for web/js/serial.js without a board.
//   node test/serial.test.mjs   (from web/; part of npm test)
// 1. crc32 against Python's zlib.crc32 (what firmware/tools/density_config.py uses).
// 2. The client against a fake board that answers like console.cpp, delivering bytes in
//    random small chunks with log lines in between, including errors and a reboot.
// 3. Byte-for-byte: what serial.js writes for put + reboot, get and info equals what
//    firmware/tools/density_config.py writes for the same operations (web/test/py_board_trace.py).
import { readFileSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';
import { crc32, hex8, Channel, Board, DeviceError, parseLoadLine } from '../js/serial.js';

const here = dirname(fileURLToPath(import.meta.url));
const configPath = join(here, '..', '..', 'hardware', 'density-proto', 'board', 'config.json');
const example = readFileSync(configPath);

let failures = 0;
function check(cond, what, detail = '') {
    console.log(`${cond ? 'ok  ' : 'FAIL'}  ${what}${!cond && detail ? `\n      ${detail}` : ''}`);
    if (!cond) failures++;
}
const enc = new TextEncoder();
const dec = new TextDecoder();
const toHex = (u8) => Buffer.from(u8).toString('hex');

function python() {
    for (const p of [process.env.PYTHON, `${process.env.HOME}/.platformio/penv/bin/python`, 'python3']) {
        if (!p) continue;
        const r = spawnSync(p, ['-c', 'import zlib'], { encoding: 'utf8' });
        if (r.status === 0) return p;
    }
    return null;
}
const PY = python();

// ---------------------------------------------------------------- 1. CRC
check(hex8(crc32(enc.encode('123456789'))) === 'cbf43926', 'crc32("123456789") = cbf43926');
{
    const vectors = [new Uint8Array(0), enc.encode('a'), example, Uint8Array.from({ length: 3000 }, (_, i) => (i * 7919) & 255)];
    if (PY) {
        const r = spawnSync(PY, ['-c', `import sys,zlib\nfor l in sys.stdin.read().split():\n print('%08x' % (zlib.crc32(bytes.fromhex(l if l!='-' else '')) & 0xffffffff))`],
            { input: vectors.map((v) => toHex(v) || '-').join('\n'), encoding: 'utf8' });
        const want = r.stdout.trim().split('\n');
        vectors.forEach((v, i) => check(hex8(crc32(v)) === want[i], `crc32 matches zlib.crc32 (vector ${i}, ${v.length} bytes)`, `${hex8(crc32(v))} vs ${want[i]}`));
    } else {
        console.log('skip  no python to compare crc32 with');
    }
}

// ---------------------------------------------------------------- 2. fake board
// Answers like src/board/density_proto/console.cpp.
class FakeBoard {
    constructor() {
        this.files = new Map([['/config.json', enc.encode('{"name":"on board"}\n')], ['/cal.json', enc.encode('{"pedals":[[1,2]]}')]]);
        this.written = [];        // every byte the host wrote, for comparison
        this.line = '';
        this.put = null;
        this.rebooted = false;
        this.corruptNextPut = false;
        this.echoWrongLen = false;
        const self = this;
        this.readable = new ReadableStream({ start(c) { self.rc = c; } });
        this.writable = new WritableStream({ write(chunk) { self._in(chunk); } });
        this._out('[      5] Density firmware, board density_proto\r\n');
    }
    // Board -> host, in random chunks of 1..7 bytes.
    _out(s) {
        if (this.rebooted) return;
        const b = typeof s === 'string' ? enc.encode(s) : s;
        for (let i = 0; i < b.length;) {
            const n = 1 + Math.floor(Math.random() * 7);
            this.rc.enqueue(b.slice(i, i + n));
            i += n;
        }
    }
    _reply(s) { this._out(s + '\r\n'); }
    _in(chunk) {
        this.written.push(...chunk);
        let i = 0;
        while (i < chunk.length) {
            if (this.put) {
                const take = Math.min(this.put.len - this.put.data.length, chunk.length - i);
                this.put.data.push(...chunk.slice(i, i + take));
                i += take;
                if (this.put.data.length === this.put.len) {
                    const data = Uint8Array.from(this.put.data);
                    if (this.corruptNextPut) { data[0] ^= 1; this.corruptNextPut = false; }
                    const crc = crc32(data);
                    if (crc !== this.put.want) this._reply(`@ERR crc mismatch (got ${hex8(crc)})`);
                    else {
                        this.files.set(this.put.path, data);
                        this._out('[   2000] Wrote ' + this.put.path + '\r\n');
                        this._reply(`@OK ${this.echoWrongLen ? this.put.len - 1 : this.put.len}`);
                    }
                    this.put = null;
                }
                continue;
            }
            const c = chunk[i++];
            if (c === 13) continue;
            if (c !== 10) { this.line += String.fromCharCode(c); continue; }
            const line = this.line;
            this.line = '';
            if (line.startsWith('@')) this._cmd(line);
        }
    }
    _cmd(line) {
        const [cmd, a1, a2, a3] = line.split(' ');
        if (cmd === '@INFO') {
            this._reply('@INFO density_proto Nov 26 2026 fs=1');
            this._reply('@FS mounted');
            this._reply('@MIDI dropped=0 superseded=0 queued=0');
            this._reply('@BOOT [      5] Density firmware, board density_proto');
            this._reply('@OK');
        } else if (cmd === '@LS') {
            for (const [p, d] of this.files) this._reply(`@FILE ${p} ${d.length}`);
            this._reply('@OK');
        } else if (cmd === '@GET') {
            const d = this.files.get(a1);
            if (!d) return this._reply(`@ERR cannot read ${a1}`);
            this._reply(`@DATA ${d.length} ${hex8(crc32(d))}`);
            this._out(d);
            this._out('\r\n');
            this._reply('@OK');
        } else if (cmd === '@PUT') {
            if (!a1 || !a2 || !a3) return this._reply('@ERR usage: @PUT <path> <len> <crc32>');
            const len = parseInt(a2, 10) || 0;
            if (len === 0) return this._reply('@ERR length 0 (or not a number): refusing to write an empty file');
            if (len > 65536) return this._reply('@ERR too big (max 65536)');
            this.put = { path: a1, len, want: parseInt(a3, 16), data: [] };
            this._reply('@READY');
        } else if (cmd === '@RM') {
            if (!this.files.delete(a1)) return this._reply(`@ERR cannot remove ${a1}`);
            this._reply('@OK');
        } else if (cmd === '@REBOOT') {
            this._reply('@OK');
            setTimeout(() => { this.rebooted = true; this.rc.close(); }, 5);
        } else {
            this._reply(`@ERR unknown command ${cmd}`);
        }
    }
}

const logs = [];
let closed = false;
const board = new FakeBoard();
const ch = new Channel(board.readable, board.writable, { onLog: (l) => logs.push(l), onClose: () => { closed = true; } });
const b = new Board(ch, { timeoutMs: 2000 });

const info = await b.info();
check(info[0] === 'INFO density_proto Nov 26 2026 fs=1' && info.length === 4, 'info lines', JSON.stringify(info));
check(logs.some((l) => l.includes('Density firmware')), 'log line before the reply went to onLog', JSON.stringify(logs));

const files = await b.ls();
check(files.length === 2 && files[0].path === '/config.json', 'ls lists files', JSON.stringify(files));

const got = await b.get('/config.json');
check(dec.decode(got) === '{"name":"on board"}\n', 'get returns the file');

await b.put('/config.json', example);
check(toHex(board.files.get('/config.json')) === toHex(example), 'put stores exactly the bytes sent');
check(logs.some((l) => l.includes('Wrote /config.json')), 'log line during put went to onLog');
const back = await b.get('/config.json');
check(toHex(back) === toHex(example), 'get after put returns the same bytes');

// a 60 KB file in many 256-byte writes
const big = enc.encode('{"_x":"' + 'y'.repeat(60000) + '"}');
await b.put('/big.json', big);
check(board.files.get('/big.json')?.length === big.length, 'put of 60 KB file');

// errors
let err = null;
try { await b.get('/missing.json'); } catch (e) { err = e; }
check(err instanceof DeviceError && /cannot read/.test(err.message), '@ERR on get becomes a DeviceError', String(err));
err = null;
try { await b.put('/config.json', new Uint8Array(0)); } catch (e) { err = e; }
check(err instanceof DeviceError && /empty/.test(err.message), 'empty upload refused locally', String(err));
err = null;
board.corruptNextPut = true;
try { await b.put('/config.json', enc.encode('{"a":1}')); } catch (e) { err = e; }
check(err instanceof DeviceError && /crc mismatch/.test(err.message), 'board-side CRC mismatch reported', String(err));
check(toHex(board.files.get('/config.json')) === toHex(example), '... and the old file is kept');
err = null;
board.echoWrongLen = true;
try { await b.put('/x.json', enc.encode('{"a":1}')); } catch (e) { err = e; }
board.echoWrongLen = false;
check(err instanceof DeviceError && /length mismatch/.test(err.message), 'wrong echoed length reported', String(err));
err = null;
try { await b.linesUntilOk('@NOPE'); } catch (e) { err = e; }
check(err instanceof DeviceError && /unknown command/.test(err.message), 'unknown command error', String(err));

// commands issued together do not interleave
const [i1, f1, g1] = await Promise.all([b.info(), b.ls(), b.get('/cal.json')]);
check(i1.length === 4 && f1.length >= 2 && dec.decode(g1) === '{"pedals":[[1,2]]}', 'concurrent commands are serialised');

// reboot closes the port
await b.reboot();
await new Promise((r) => setTimeout(r, 50));
check(closed && ch.closed, 'reboot: channel sees the port close');
err = null;
try { await b.info(); } catch (e) { err = e; }
check(err instanceof DeviceError, 'commands after the port closed fail cleanly', String(err));

// load-result lines from density_app.cpp
check(parseLoadLine('[   1612] config loaded: Density proto')?.kind === 'loaded', 'parse "config loaded"');
check(parseLoadLine('[   1612] config.json: group 1 ("knobs"): bad')?.text === 'group 1 ("knobs"): bad', 'parse "config.json: <error>"');
check(parseLoadLine('[    1] LittleFS mounted') === null, 'other log lines are not load results');

// ---------------------------------------------------------------- 3. same bytes as density_config.py
if (PY) {
    const r = spawnSync(PY, [join(here, 'py_board_trace.py'), configPath], { encoding: 'utf8' });
    if (r.status !== 0) {
        check(false, 'py_board_trace.py ran', r.stderr);
    } else {
        const py = JSON.parse(r.stdout);
        check(py.stored_ok, 'python client stored the file on its fake board');
        const trace = async (fn) => {
            const fb = new FakeBoard();
            const c = new Channel(fb.readable, fb.writable);
            const bb = new Board(c, { timeoutMs: 2000 });
            await fn(bb);
            return toHex(fb.written);
        };
        const jsPut = await trace(async (bb) => { await bb.put('/config.json', example); await bb.ch.write('@REBOOT\n'); });
        check(jsPut === py.put, 'put + reboot: bytes written equal density_config.py\'s',
              `js ${jsPut.length / 2} bytes, py ${py.put.length / 2} bytes`);
        const jsGet = await trace(async (bb) => { await bb.get('/config.json'); });
        check(jsGet === py.get, 'get: bytes written equal density_config.py\'s');
        const jsInfo = await trace(async (bb) => { await bb.info(); });
        check(jsInfo === py.info, 'info: bytes written equal density_config.py\'s');
        check(py.info_lines.length === 2 && py.info_lines[0].startsWith('@INFO'), 'python info lines parsed', JSON.stringify(py.info_lines));
    }
} else {
    console.log('skip  no python: byte comparison with density_config.py not run');
}

console.log(failures ? `\n${failures} check(s) FAILED` : '\nall checks passed');
process.exit(failures ? 1 : 0);
