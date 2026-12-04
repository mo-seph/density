// The Device tab: talk to a real controller over Web SerialPort (Chrome and Edge), using the
// protocol in serial.js (the same one tools/density_config.py speaks).
//
// Upload: validate with the firmware's own loader (refuse if it fails) -> @PUT with CRC ->
// @REBOOT -> wait for the board to come back on USB -> reopen -> read /config.json back and
// compare -> report the load result if the board printed it while we were listening.
import { Channel, Board, crc32, hex8, parseLoadLine } from './serial.js';

const $ = (id) => document.getElementById(id);
const RP_VID = 0x2e8a;   // Raspberry Pi; arduino-pico's default VID
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const enc = new TextEncoder();
const dec = new TextDecoder();

export class DevicePanel {
    constructor(app) {
        this.app = app;
        this.port = null;
        this.channel = null;
        this.board = null;
        this.busy = false;
        this.closing = false;
        this.portIds = null;   // { usbVendorId, usbProductId } of the board, to find it again
        this.loadLines = null; // collecting load-result lines after a reboot

        this.supported = typeof navigator !== 'undefined' && 'serial' in navigator && window.isSecureContext;
        if (!this.supported) {
            $('serial-unsupported').hidden = false;
            if ('serial' in navigator && !window.isSecureContext) {
                $('serial-unsupported').innerHTML = 'Web Serial needs a secure page: open this from <code>http://localhost</code> or <code>https://</code>. The editor and simulator work here.';
            }
            $('dev-connect').disabled = true;
        } else {
            navigator.serial.addEventListener('disconnect', (e) => { if (e.target === this.port) this.log('USB: board disconnected', 'warn'); });
        }

        $('dev-connect').addEventListener('click', () => this.connect());
        $('dev-disconnect').addEventListener('click', () => this.disconnect());
        $('dev-info').addEventListener('click', () => this.task(() => this.showInfo()));
        $('dev-ls').addEventListener('click', () => this.task(() => this.listFiles()));
        $('dev-reboot').addEventListener('click', () => this.task(() => this.rebootAndWait(false)));
        $('dev-upload').addEventListener('click', () => this.task(() => this.upload()));
        $('dev-download').addEventListener('click', () => this.task(() => this.download()));
        $('dev-log-clear').addEventListener('click', () => { $('dev-log').innerHTML = ''; });
        app.on('validation', () => this.showCheck());
        this.showCheck();
        this.updateButtons();
    }

    setVisible() { this.showCheck(); }

    // ---------------------------------------------------------------- ui helpers
    log(text, cls) {
        const box = $('dev-log');
        const d = document.createElement('div');
        d.textContent = text;
        if (cls) d.className = cls;
        box.append(d);
        while (box.childElementCount > 500) box.firstChild.remove();
        box.scrollTop = box.scrollHeight;
    }

    step(text, cls) {
        const li = document.createElement('li');
        li.textContent = text;
        if (cls) li.className = cls;
        $('dev-steps').append(li);
        return li;
    }

    setState(text, on) {
        const s = $('dev-state');
        s.textContent = text;
        s.className = 'dev-state' + (on ? ' on' : '');
    }

    updateButtons() {
        const c = !!this.board && !this.channel?.closed;
        $('dev-connect').disabled = !this.supported || c || this.busy;
        $('dev-disconnect').disabled = !c || this.busy;
        for (const id of ['dev-info', 'dev-ls', 'dev-reboot', 'dev-download']) $(id).disabled = !c || this.busy;
        const v = this.app.validation;
        $('dev-upload').disabled = !c || this.busy || !v || !v.ok;
    }

    showCheck() {
        const v = this.app.validation;
        const box = $('dev-check');
        if (!v) { box.textContent = ''; return; }
        const bytes = enc.encode(this.app.text).length;
        if (!v.ok) {
            box.className = 'dev-check err';
            box.textContent = `The editor's config has an error, so it will not be uploaded: ${v.error}`;
        } else if (bytes > 65536) {
            box.className = 'dev-check err';
            box.textContent = `The config is ${bytes} bytes; the board takes at most 65536.`;
        } else {
            box.className = 'dev-check ok';
            box.textContent = `Editor config: valid, ${bytes} bytes${v.warnings.length ? `, ${v.warnings.length} warning(s)` : ''}.`;
        }
        this.updateButtons();
    }

    async task(fn) {
        if (this.busy) return;
        this.busy = true;
        this.updateButtons();
        try {
            await fn();
        } catch (e) {
            this.step(e.message || String(e), 'err');
            this.log('Error: ' + (e.message || e), 'err');
        } finally {
            this.busy = false;
            this.updateButtons();
        }
    }

    // ---------------------------------------------------------------- connection
    async connect() {
        let port;
        try {
            const filters = $('dev-allports').checked ? [] : [{ usbVendorId: RP_VID }];
            port = await navigator.serial.requestPort({ filters });
        } catch (e) {
            return;   // the user closed the chooser
        }
        await this.task(async () => {
            await this.open(port);
            await this.showInfo();
        });
    }

    async open(port) {
        // 115200 like the Python tool. Never 1200: that baud rate means "reboot to bootloader".
        await port.open({ baudRate: 115200 });
        try { await port.setSignals({ dataTerminalReady: true, requestToSend: true }); } catch (e) { /* not all drivers */ }
        this.port = port;
        const info = port.getInfo();
        if (info.usbVendorId !== undefined) this.portIds = { usbVendorId: info.usbVendorId, usbProductId: info.usbProductId };
        this.closing = false;
        this.channel = new Channel(port.readable, port.writable, {
            onLog: (l) => this.onLogLine(l),
            onClose: () => this.onPortClosed(port),
        });
        this.board = new Board(this.channel);
        const id = info.usbVendorId !== undefined ? ` (USB ${info.usbVendorId.toString(16).padStart(4, '0')}:${(info.usbProductId ?? 0).toString(16).padStart(4, '0')})` : '';
        this.setState('Connected' + id, true);
        this.log('Port opened' + id, 'good');
        this.updateButtons();
    }

    onLogLine(l) {
        const r = parseLoadLine(l);
        this.log(l, r ? (r.kind === 'loaded' ? 'good' : r.kind === 'warning' ? 'warn' : 'err') : undefined);
        if (r && this.loadLines) this.loadLines.push(r);
    }

    async onPortClosed(port) {
        if (port !== this.port) return;
        const ch = this.channel;
        try { await ch?.close(); } catch (e) { /* ignore */ }
        try { await port.close(); } catch (e) { /* already gone */ }
        if (this.channel !== ch) return;   // already reconnected meanwhile
        this.board = null;
        if (!this.closing) {
            this.setState('Port closed (board rebooted or unplugged).', false);
            this.log('Port closed', 'warn');
        }
        this.updateButtons();
    }

    async disconnect() {
        this.closing = true;
        const port = this.port;
        try { await this.channel?.close(); } catch (e) { /* ignore */ }
        try { await port?.close(); } catch (e) { /* ignore */ }
        this.port = this.channel = this.board = null;
        this.setState('Not connected.', false);
        this.log('Disconnected');
        this.updateButtons();
    }

    // Wait for the board to disappear (if it has not yet) and come back, then reopen it.
    async reconnect(timeoutMs = 15000) {
        const old = this.port;
        const t0 = Date.now();
        while (this.channel && !this.channel.closed && Date.now() - t0 < 3000) await sleep(50);
        if (this.channel && !this.channel.closed) {
            // Still open: the board did not drop off USB. Close and reopen anyway.
            this.closing = true;
            await this.channel.close().catch(() => {});
            await old.close().catch(() => {});
        }
        this.port = null;
        const ids = this.portIds;
        while (Date.now() - t0 < timeoutMs) {
            await sleep(300);
            const ports = await navigator.serial.getPorts();
            for (const p of ports) {
                const i = p.getInfo();
                if (ids && (i.usbVendorId !== ids.usbVendorId || i.usbProductId !== ids.usbProductId)) continue;
                try {
                    await this.open(p);
                    return true;
                } catch (e) {
                    // still enumerating, or the stale port object: try again
                }
            }
        }
        this.setState('The board did not come back. Unplug and replug it, then Connect again.', false);
        return false;
    }

    // ---------------------------------------------------------------- commands
    async showInfo() {
        const lines = await this.board.info();
        $('dev-info-out').textContent = lines.join('\n');
        const head = lines.find((l) => l.startsWith('INFO '));
        if (head) this.setState('Connected: ' + head.slice(5), true);
        return lines;
    }

    async listFiles() {
        const files = await this.board.ls();
        $('dev-info-out').textContent = files.length ? files.map((f) => `${f.path}  ${f.size ?? '?'} bytes`).join('\n') : '(no files)';
    }

    async download() {
        $('dev-steps').innerHTML = '';
        const data = await this.board.get('/config.json');
        const text = dec.decode(data);
        this.step(`Read /config.json from the board: ${data.length} bytes, CRC ${hex8(crc32(data))} checked.`, 'good');
        if (text === this.app.text) { this.step('It is the same as the editor\'s text.'); return; }
        if (!confirm('Replace the editor contents with the config from the board?')) { this.step('Not loaded into the editor.'); return; }
        this.app.fileName = 'config.json';
        this.app.setText(text, 'device');
        this.app.validateNow();
        this.step('Loaded into the editor.', 'good');
    }

    async rebootAndWait(collect) {
        this.loadLines = collect ? [] : null;
        this.step('Rebooting the board…');
        this.closing = true;
        await this.board.reboot();
        this.step('Waiting for it to come back on USB…');
        const ok = await this.reconnect();
        if (!ok) throw new Error('The board did not reappear within 15 s.');
        this.step('Reconnected.', 'good');
        // The application prints its load result just after the boot report; give it a moment.
        if (collect) await sleep(2500);
        return ok;
    }

    async upload() {
        $('dev-steps').innerHTML = '';
        const v = this.app.validateNow();
        if (!v || !v.ok) {
            this.step(`Not uploaded: the firmware's loader rejects this config (${v ? v.error : 'not checked'}).`, 'err');
            return;
        }
        const data = enc.encode(this.app.text);
        if (data.length > 65536) { this.step('Not uploaded: larger than the board\'s 64 KB limit.', 'err'); return; }
        if (v.warnings.length) this.step(`Valid with ${v.warnings.length} warning(s): ${v.warnings.join('; ')}`, 'warn');
        else this.step('Valid (checked with the firmware\'s own loader).', 'good');

        const crc = hex8(crc32(data));
        await this.board.put('/config.json', data);
        this.step(`Written to /config.json: ${data.length} bytes, CRC ${crc} confirmed by the board.`, 'good');

        await this.rebootAndWait(true);

        // Read it back: proves what is on flash now.
        const back = await this.board.get('/config.json');
        if (back.length === data.length && crc32(back) === crc32(data)) this.step('Read back from the board: identical.', 'good');
        else this.step(`Read back differs from what was sent (${back.length} bytes, CRC ${hex8(crc32(back))}).`, 'err');

        await this.showInfo().catch(() => {});

        const lines = this.loadLines || [];
        this.loadLines = null;
        const err = lines.find((l) => l.kind === 'error' || l.kind === 'missing');
        const ok = lines.find((l) => l.kind === 'loaded');
        const warns = lines.filter((l) => l.kind === 'warning');
        if (err) this.step(`The board reports: ${err.text}`, 'err');
        else if (ok) this.step(`The board reports: config loaded ("${ok.text}")${warns.length ? `, ${warns.length} warning(s)` : ''}.`, 'good');
        else this.step('The board did not print its load result while the page was listening (its @INFO boot report ends before the config is read). The firmware\'s own loader, run here on this exact file, accepted it, so the board loads it the same way.', 'warn');
    }
}
