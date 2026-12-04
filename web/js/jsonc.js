// JSON helpers for the editor. The firmware accepts // and /* */ comments and a UTF-8 BOM;
// JSON.parse does not, so strip them first. This parse is only for the form: whether a
// config is valid is always decided by the firmware's own loader (firmware.js validate()).

export function stripComments(text) {
    let out = '';
    let i = 0;
    const n = text.length;
    if (text.charCodeAt(0) === 0xfeff) i = 1;
    while (i < n) {
        const c = text[i];
        if (c === '"') {
            const start = i++;
            while (i < n && text[i] !== '"') i += text[i] === '\\' ? 2 : 1;
            i++;
            out += text.slice(start, i);
        } else if (c === '/' && text[i + 1] === '/') {
            while (i < n && text[i] !== '\n') i++;
        } else if (c === '/' && text[i + 1] === '*') {
            i += 2;
            while (i < n && !(text[i] === '*' && text[i + 1] === '/')) {
                if (text[i] === '\n') out += '\n';   // keep line numbers
                i++;
            }
            i += 2;
        } else {
            out += c;
            i++;
        }
    }
    return out;
}

export function hasComments(text) {
    return stripComments(text).replace(/\s+/g, '') !== text.replace(/^﻿/, '').replace(/\s+/g, '');
}

// { ok: true, value } or { ok: false, error }
export function parseJsonc(text) {
    try {
        return { ok: true, value: JSON.parse(stripComments(text)) };
    } catch (e) {
        return { ok: false, error: e.message };
    }
}

// Pretty print in the style of the example configs (hardware/density-proto/board/config.json): an object or array whose members are all
// plain values (or short lists of plain values) goes on one line if it fits; anything
// holding nested objects is spread over lines.
export function formatJson(value, width = 110) {
    const isPlain = (v) => v === null || typeof v !== 'object';
    const flat = (v) => isPlain(v) || (Array.isArray(v) && v.every(isPlain));
    const oneLine = (v) => {
        if (isPlain(v)) return JSON.stringify(v);
        if (Array.isArray(v)) return v.length ? '[' + v.map(oneLine).join(', ') + ']' : '[]';
        const keys = Object.keys(v);
        return keys.length ? '{ ' + keys.map((k) => JSON.stringify(k) + ': ' + oneLine(v[k])).join(', ') + ' }' : '{}';
    };
    const fmt = (v, indent, lead) => {
        if (isPlain(v)) return JSON.stringify(v);
        const members = Array.isArray(v) ? v : Object.values(v);
        if (members.every(flat)) {
            const s = oneLine(v);
            if (indent.length + lead + s.length <= width) return s;
        }
        const inner = indent + '  ';
        if (Array.isArray(v)) {
            if (!v.length) return '[]';
            return '[\n' + v.map((x) => inner + fmt(x, inner, 0)).join(',\n') + '\n' + indent + ']';
        }
        const keys = Object.keys(v);
        if (!keys.length) return '{}';
        return '{\n' + keys.map((k) => {
            const head = JSON.stringify(k) + ': ';
            return inner + head + fmt(v[k], inner, head.length);
        }).join(',\n') + '\n' + indent + '}';
    };
    return fmt(value, '', 0) + '\n';
}
