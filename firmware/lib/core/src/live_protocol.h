// The byte layouts of the Live labels protocol (LIVE_SYSEX.md), firmware side: the only place
// they are written down in C++. The Live script's copy is ImproControl/_ImproControl/labels.py;
// both are checked against test/live_sysex_examples.json.
//
// Every message:  F0 7D 44 6E <version=01> <command> <fields...> F7
//   7D = the MIDI "non-commercial / educational" manufacturer id; 44 6E = "Dn", our signature.
//
//   01 LABEL  bank kind index group text...   host -> controller   (empty text = remove)
//   02 VALUE  bank control text...            host -> controller   (empty text = remove)
//   03 CLEAR                                  host -> controller   (forget every label and value)
//   10 HELLO  name_chars                      controller -> host   (send me everything)
//
// kind: 0 bank title (index 0), 1 group ("unit": a row of knobs, one device or track),
//       2 analog control (index = AnalogId), 3 pad (index = PadId).
// group: for a control or pad, the group it belongs to; 7F = none (and for kinds 0 and 1).
// Fields are single data bytes (0-127). Text is 7-bit ASCII 20-7E; other bytes read as '?';
// anything past kMaxText characters is cut off. Unknown versions and commands are ignored.
// Header-only, so the board drivers and the browser Hal can use it too.
#pragma once
#include <cstddef>
#include <cstdint>

namespace density {
namespace live {

constexpr uint8_t kManufacturer = 0x7D;
constexpr uint8_t kSig0 = 0x44, kSig1 = 0x6E;   // "Dn"
constexpr uint8_t kVersion = 1;
constexpr size_t kHeader = 6;                    // F0 7D 44 6E version command
constexpr size_t kMaxText = 16;                  // characters kept per label or value
constexpr uint8_t kNoGroup = 0x7F;

enum Command : uint8_t { kLabel = 0x01, kValue = 0x02, kClear = 0x03, kHello = 0x10 };
enum class Kind : uint8_t { Title = 0, Group = 1, Control = 2, Pad = 3 };
constexpr uint8_t kNumKinds = 4;

struct Message {
    uint8_t command = 0;
    uint8_t bank = 0;
    Kind kind = Kind::Title;
    uint8_t index = 0;
    uint8_t group = kNoGroup;
    uint8_t nameChars = 0;          // HELLO
    char text[kMaxText + 1] = {};   // LABEL, VALUE; always NUL-terminated
    uint8_t textLen = 0;
};

enum class Decoded : uint8_t {
    Ok,
    NotOurs,      // not F0 7D 44 6E ... F7: someone else's SysEx (or not SysEx at all)
    OtherVersion, // ours, but a version this firmware does not know
    Unknown,      // ours, this version, unknown command
    Malformed,    // ours, but fields missing or out of range
};

inline bool isOurs(const uint8_t* d, size_t n) {
    return d && n >= 5 && d[0] == 0xF0 && d[1] == kManufacturer && d[2] == kSig0 && d[3] == kSig1 &&
           d[n - 1] == 0xF7;
}

inline Decoded decode(const uint8_t* d, size_t n, Message& m) {
    m = Message{};
    if (!isOurs(d, n)) return Decoded::NotOurs;
    if (n < kHeader + 1) return Decoded::Malformed;   // version and command, then F7
    if (d[4] != kVersion) return Decoded::OtherVersion;
    m.command = d[5];
    const uint8_t* f = d + kHeader;       // first field
    const size_t nf = n - kHeader - 1;    // field bytes before F7
    for (size_t i = 0; i < nf; ++i)
        if (f[i] & 0x80) return Decoded::Malformed;
    size_t textAt = 0;
    switch (m.command) {
        case kLabel:
            if (nf < 4 || f[1] >= kNumKinds) return Decoded::Malformed;
            m.bank = f[0];
            m.kind = static_cast<Kind>(f[1]);
            m.index = f[2];
            m.group = f[3];
            textAt = 4;
            break;
        case kValue:
            if (nf < 2) return Decoded::Malformed;
            m.bank = f[0];
            m.kind = Kind::Control;
            m.index = f[1];
            textAt = 2;
            break;
        case kClear:
            return nf == 0 ? Decoded::Ok : Decoded::Malformed;
        case kHello:
            if (nf < 1) return Decoded::Malformed;
            m.nameChars = f[0];
            return Decoded::Ok;
        default:
            return Decoded::Unknown;
    }
    size_t len = nf - textAt;
    if (len > kMaxText) len = kMaxText;
    for (size_t i = 0; i < len; ++i) {
        const uint8_t c = f[textAt + i];
        m.text[i] = (c >= 0x20 && c <= 0x7E) ? static_cast<char>(c) : '?';
    }
    m.text[len] = 0;
    m.textLen = static_cast<uint8_t>(len);
    return Decoded::Ok;
}

// Encoders: write into out (cap bytes), return the length, 0 if it does not fit. Text is
// cut at kMaxText; bytes outside 20-7E are sent as '?'.
namespace detail {
inline size_t head(uint8_t* out, size_t cap, uint8_t command) {
    if (cap < kHeader + 1) return 0;
    out[0] = 0xF0;
    out[1] = kManufacturer;
    out[2] = kSig0;
    out[3] = kSig1;
    out[4] = kVersion;
    out[5] = command;
    return kHeader;
}
inline size_t text(uint8_t* out, size_t cap, size_t n, const char* s) {
    for (size_t i = 0; s && s[i] && i < kMaxText; ++i) {
        if (n + 1 >= cap) return 0;
        const uint8_t c = static_cast<uint8_t>(s[i]);
        out[n++] = (c >= 0x20 && c <= 0x7E) ? c : '?';
    }
    return n;
}
inline size_t tail(uint8_t* out, size_t cap, size_t n) {
    if (n == 0 || n >= cap) return 0;
    out[n++] = 0xF7;
    return n;
}
}  // namespace detail

inline size_t encodeLabel(uint8_t* out, size_t cap, uint8_t bank, Kind kind, uint8_t index,
                          uint8_t group, const char* text) {
    size_t n = detail::head(out, cap, kLabel);
    if (!n || n + 4 >= cap) return 0;
    out[n++] = bank & 0x7F;
    out[n++] = static_cast<uint8_t>(kind) & 0x7F;
    out[n++] = index & 0x7F;
    out[n++] = group & 0x7F;
    n = detail::text(out, cap, n, text);
    return detail::tail(out, cap, n);
}

inline size_t encodeValue(uint8_t* out, size_t cap, uint8_t bank, uint8_t control, const char* text) {
    size_t n = detail::head(out, cap, kValue);
    if (!n || n + 2 >= cap) return 0;
    out[n++] = bank & 0x7F;
    out[n++] = control & 0x7F;
    n = detail::text(out, cap, n, text);
    return detail::tail(out, cap, n);
}

inline size_t encodeClear(uint8_t* out, size_t cap) {
    return detail::tail(out, cap, detail::head(out, cap, kClear));
}

inline size_t encodeHello(uint8_t* out, size_t cap, uint8_t nameChars) {
    size_t n = detail::head(out, cap, kHello);
    if (!n || n + 1 >= cap) return 0;
    out[n++] = nameChars & 0x7F;
    return detail::tail(out, cap, n);
}

}  // namespace live
}  // namespace density
