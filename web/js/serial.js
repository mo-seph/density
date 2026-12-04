// The board's serial console protocol (src/board/density_proto/console.cpp), as spoken by
// tools/density_config.py, over any pair of byte streams. No DOM here: the Web Serial glue is
// in device.js, and web/test/serial.test.mjs drives this with a fake port in node.
//
// Commands are lines starting with '@'; replies are lines starting with '@'. Anything else
// the board prints is a log line and is passed to onLog.

export function crc32(bytes) {
    let c = 0xffffffff;
    for (let i = 0; i < bytes.length; ++i) {
        c ^= bytes[i];
        for (let k = 0; k < 8; ++k) c = (c >>> 1) ^ (0xedb88320 & -(c & 1));
    }
    return (c ^ 0xffffffff) >>> 0;
}

export const hex8 = (n) => (n >>> 0).toString(16).padStart(8, '0');

export class TimeoutError extends Error {}
export class DeviceError extends Error {}   // the board answered @ERR, or something unexpected

const enc = new TextEncoder();
const dec = new TextDecoder();

// Bytes in from a ReadableStream, bytes out to a WritableStream.
// While no command is running, complete lines are handed to onLog as they arrive.
export class Channel {
    constructor(readable, writable, { onLog = () => {}, onClose = () => {} } = {}) {
        this.onLog = onLog;
        this.onClose = onClose;
        this.buf = new Uint8Array(0);
        this.waiter = null;
        this.closed = false;
        this.busy = false;
        this.queue = Promise.resolve();
        this.reader = readable.getReader();
        this.writer = writable.getWriter();
        this.pump = this._pump();
    }

    async _pump() {
        try {
            for (;;) {
                const { value, done } = await this.reader.read();
                if (done) break;
                if (value && value.length) {
                    const b = new Uint8Array(this.buf.length + value.length);
                    b.set(this.buf);
                    b.set(value, this.buf.length);
                    this.buf = b;
                    if (!this.busy) this._drainLogs();
                    this._wake();
                }
            }
        } catch (e) {
            // the port went away (board rebooted or unplugged)
        }
        this.closed = true;
        this._wake();
        this.onClose();
    }

    _wake() {
        const w = this.waiter;
        this.waiter = null;
        if (w) w();
    }

    _wait(deadline) {
        return new Promise((resolve, reject) => {
            const left = deadline - Date.now();
            if (left <= 0) return reject(new TimeoutError('no reply from board'));
            const t = setTimeout(() => { this.waiter = null; reject(new TimeoutError('no reply from board')); }, left);
            this.waiter = () => { clearTimeout(t); resolve(); };
        });
    }

    // Take one complete line (without "\r\n") from the buffer, or null.
    _takeLine() {
        const i = this.buf.indexOf(10);
        if (i < 0) return null;
        let line = dec.decode(this.buf.subarray(0, i));
        this.buf = this.buf.slice(i + 1);
        if (line.endsWith('\r')) line = line.slice(0, -1);
        return line;
    }

    _drainLogs() {
        let l;
        while ((l = this._takeLine()) !== null) {
            const t = l.trim();
            if (t) this.onLog(t);
        }
    }

    async write(bytes) {
        if (typeof bytes === 'string') bytes = enc.encode(bytes);
        await this.writer.write(bytes);
    }

    // Next line starting with '@'; log lines met on the way go to onLog.
    async reply(timeoutMs = 5000) {
        const deadline = Date.now() + timeoutMs;
        for (;;) {
            let l;
            while ((l = this._takeLine()) !== null) {
                const t = l.trim();
                if (t.startsWith('@')) return t;
                if (t) this.onLog(t);
            }
            if (this.closed) throw new DeviceError('the port closed');
            await this._wait(deadline);
        }
    }

    async readExact(n, timeoutMs = 5000) {
        const deadline = Date.now() + timeoutMs;
        while (this.buf.length < n) {
            if (this.closed) throw new DeviceError('the port closed');
            await this._wait(deadline).catch(() => {
                throw new TimeoutError(`short read: ${this.buf.length} of ${n} bytes`);
            });
        }
        const out = this.buf.slice(0, n);
        this.buf = this.buf.slice(n);
        return out;
    }

    // Run fn with the channel to itself (commands never interleave).
    exclusive(fn) {
        const run = async () => {
            this.busy = true;
            try { return await fn(); } finally {
                this.busy = false;
                this._drainLogs();
            }
        };
        const p = this.queue.then(run, run);
        this.queue = p.catch(() => {});
        return p;
    }

    async close() {
        try { await this.reader.cancel(); } catch (e) { /* already gone */ }
        try { this.reader.releaseLock(); } catch (e) { /* ignore */ }
        try { await this.writer.close(); } catch (e) { /* ignore */ }
        try { this.writer.releaseLock(); } catch (e) { /* ignore */ }
        await this.pump.catch(() => {});
    }
}

// The commands, as tools/density_config.py implements them.
export class Board {
    constructor(channel, { timeoutMs = 5000 } = {}) {
        this.ch = channel;
        this.timeoutMs = timeoutMs;
    }

    async _send(line) { await this.ch.write(line + '\n'); }

    async _expectOk() {
        const r = await this.ch.reply(this.timeoutMs);
        if (r.startsWith('@ERR')) throw new DeviceError(r.slice(5));
        if (!r.startsWith('@OK')) throw new DeviceError('unexpected reply: ' + r);
        return r;
    }

    // Lines up to @OK (without the leading '@').
    linesUntilOk(cmd) {
        return this.ch.exclusive(async () => {
            await this._send(cmd);
            const out = [];
            for (;;) {
                const r = await this.ch.reply(this.timeoutMs);
                if (r.startsWith('@OK')) return out;
                if (r.startsWith('@ERR')) throw new DeviceError(r.slice(5));
                out.push(r.slice(1));
            }
        });
    }

    info() { return this.linesUntilOk('@INFO'); }

    async ls() {
        const lines = await this.linesUntilOk('@LS');
        return lines.map((l) => {
            const m = /^FILE (\S+) (\d+)/.exec(l);
            return m ? { path: m[1], size: Number(m[2]) } : { path: l, size: null };
        });
    }

    get(path) {
        return this.ch.exclusive(async () => {
            await this._send('@GET ' + path);
            const r = await this.ch.reply(this.timeoutMs);
            if (r.startsWith('@ERR')) throw new DeviceError(r.slice(5));
            const m = /^@DATA (\d+) ([0-9a-fA-F]+)$/.exec(r);
            if (!m) throw new DeviceError('unexpected reply: ' + r);
            const data = await this.ch.readExact(Number(m[1]), this.timeoutMs);
            await this._expectOk();
            if (crc32(data) !== parseInt(m[2], 16)) throw new DeviceError('CRC mismatch on download');
            return data;
        });
    }

    put(path, data) {
        if (typeof data === 'string') data = enc.encode(data);
        if (!data.length) return Promise.reject(new DeviceError('refusing to upload an empty file (the board rejects length 0)'));
        return this.ch.exclusive(async () => {
            await this._send(`@PUT ${path} ${data.length} ${hex8(crc32(data))}`);
            const r = await this.ch.reply(this.timeoutMs);
            if (r !== '@READY') throw new DeviceError(r.startsWith('@ERR') ? r.slice(5) : 'unexpected reply: ' + r);
            for (let i = 0; i < data.length; i += 256) await this.ch.write(data.subarray(i, i + 256));
            const ok = await this._expectOk();
            const parts = ok.split(/\s+/);
            if (parts.length !== 2 || !/^\d+$/.test(parts[1]))
                throw new DeviceError(`board replied '${ok}' to the upload, expected '@OK ${data.length}': the file may not have been written correctly`);
            if (Number(parts[1]) !== data.length)
                throw new DeviceError(`length mismatch: sent ${data.length} bytes but the board says it wrote ${parts[1]}`);
            return ok;
        });
    }

    rm(path) { return this.linesUntilOk('@RM ' + path); }

    // The board replies @OK and restarts; the reply may be lost as the port drops.
    reboot() {
        return this.ch.exclusive(async () => {
            await this._send('@REBOOT');
            try { await this.ch.reply(1500); } catch (e) { /* gone already */ }
        });
    }
}

// What the application prints about /config.json after a boot (density_app.cpp), from a log
// line such as "[   1612] config loaded: Density proto". null if the line is something else.
export function parseLoadLine(line) {
    const t = line.replace(/^\[\s*\d+\]\s*/, '');
    let m;
    if ((m = /^config loaded: (.*)$/.exec(t))) return { kind: 'loaded', text: m[1] };
    if ((m = /^config\.json: (.*)$/.exec(t))) return { kind: 'error', text: m[1] };
    if ((m = /^config warning: (.*)$/.exec(t))) return { kind: 'warning', text: m[1] };
    if (/^No config\.json/.test(t)) return { kind: 'missing', text: t };
    return null;
}
