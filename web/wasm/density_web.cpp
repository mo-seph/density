// The Density firmware core (lib/core) running in a browser.
//
// WebHal implements density::Hal for the simulator: every input is set from JavaScript,
// time only moves when JavaScript steps it, and every output (LEDs, display framebuffers,
// MIDI, log, files) is kept in memory for JavaScript to read. density::App runs on top of
// it unchanged, so what the page shows is the firmware's own behaviour.
//
// The C API at the bottom is what web/js/firmware.js calls. Strings returned to JS point at
// a buffer that stays valid until the next call that returns a string.
//
// Build: web/build.sh (Emscripten).
#include "density/hal.h"
#include "density/model.h"
#include "config_loader.h"
#include "density_app.h"
#include "boards/boards.h"
#include "live_protocol.h"
#include "sysex.h"
#include "glcdfont.h"

#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define API extern "C" EMSCRIPTEN_KEEPALIVE
#else
#define API extern "C"
#endif

namespace density {
namespace web {

constexpr int kW = 128, kH = 64;

// ------------------------------------------------------------------------------ display
// A 128 x 64 1-bit framebuffer drawn the way the board draws it: the board's OledDisplay
// uses an Adafruit GFX canvas with the classic font, text wrap off, cp437 off, and
// opaque text (background colour set), so this reproduces Adafruit_GFX::write/drawChar.
// One byte per pixel (0 or 1) to keep the JavaScript side trivial.
class FbDisplay : public Display {
public:
    uint8_t draw[kW * kH] = {};    // what the core is drawing into
    uint8_t glass[kW * kH] = {};   // what was last flushed: what the screen shows
    uint32_t flushes = 0;

    uint8_t width() const override { return kW; }
    uint8_t height() const override { return kH; }
    void clear() override { std::memset(draw, 0, sizeof draw); }

    void text(int16_t x, int16_t y, const char* s, uint8_t size, bool inverted) override {
        if (!s) return;
        if (size == 0) size = 1;
        const uint8_t fg = inverted ? 0 : 1, bg = inverted ? 1 : 0;
        int16_t cx = x, cy = y;
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p; ++p) {
            const unsigned char c = *p;
            if (c == '\n') {   // GFX: back to column 0 (not to x), down one line
                cx = 0;
                cy += size * 8;
            } else if (c != '\r') {
                drawChar(cx, cy, c, fg, bg, size);
                cx += size * 6;
            }
        }
    }
    void rect(int16_t x, int16_t y, int16_t w, int16_t h, bool filled) override {
        if (filled) {
            fillRect(x, y, w, h, 1);
        } else {   // Adafruit_GFX::drawRect
            hline(x, y, w);
            hline(x, y + h - 1, w);
            vline(x, y, h);
            vline(x + w - 1, y, h);
        }
    }
    void hline(int16_t x, int16_t y, int16_t w) override { fillRect(x, y, w, 1, 1); }
    void vline(int16_t x, int16_t y, int16_t h) override { fillRect(x, y, 1, h, 1); }

    void flush() {
        std::memcpy(glass, draw, sizeof glass);
        ++flushes;
    }
    void reset() {
        std::memset(draw, 0, sizeof draw);
        std::memset(glass, 0, sizeof glass);
        flushes = 0;
    }

private:
    void pixel(int x, int y, uint8_t c) {
        if (x < 0 || y < 0 || x >= kW || y >= kH) return;
        draw[y * kW + x] = c;
    }
    void fillRect(int x, int y, int w, int h, uint8_t c) {
        if (w < 0) { x += w + 1; w = -w; }
        if (h < 0) { y += h + 1; h = -h; }
        for (int j = y; j < y + h; ++j)
            for (int i = x; i < x + w; ++i) pixel(i, j, c);
    }
    // Adafruit_GFX::drawChar, classic font branch.
    void drawChar(int x, int y, unsigned char c, uint8_t color, uint8_t bg, uint8_t size) {
        if (x >= kW || y >= kH || x + 6 * size - 1 < 0 || y + 8 * size - 1 < 0) return;
        if (c >= 176) c++;   // GFX's 'classic' (non-cp437) charset quirk
        for (int i = 0; i < 5; ++i) {
            uint8_t line = font[c * 5 + i];
            for (int j = 0; j < 8; ++j, line >>= 1) {
                if (line & 1) fillRect(x + i * size, y + j * size, size, size, color);
                else if (bg != color) fillRect(x + i * size, y + j * size, size, size, bg);
            }
        }
        if (bg != color) fillRect(x + 5 * size, y, size, 8 * size, bg);
    }
};

// ------------------------------------------------------------------------------ hal
struct TimedMidi {
    uint32_t ms;
    uint8_t type, channel, number, value;   // type: 1 = CC, 2 = note (MidiType)
};

class WebHal : public Hal {
public:
    HardwareInfo hw;
    uint64_t timeUs = 0;
    uint16_t raw[kMaxAnalog] = {};
    bool pads[kMaxPads] = {};
    int encSteps[kMaxEncoders] = {};
    bool encPress[kMaxEncoders] = {};
    uint8_t leds[kMaxPads * 3] = {};   // linear RGB as the core set it, before the driver's gamma
    uint32_t ledShows = 0;
    FbDisplay displays[kMaxDisplays];
    std::vector<TimedMidi> sent;
    std::deque<MidiMsg> incoming;
    // SysEx in: bytes from the page go through the same reassembly a board driver does.
    SysExAssembler<kMaxSysEx> sysexAsm;
    std::deque<std::vector<uint8_t>> sysexIn;
    std::vector<std::vector<uint8_t>> sysexOut;
    uint32_t sysexDropped = 0;
    std::map<std::string, std::string> files;   // survives a reboot, like flash
    std::vector<std::string> logs;

    const boards::BoardDesc* board = &boards::kProto;
    std::string hwName;

    WebHal() { setBoard(boards::kProto); }

    // Which board is simulated: counts and padUnder from lib/core/src/boards/ (the same
    // description the board's own driver uses). Inputs and outputs start again from rest.
    void setBoard(const boards::BoardDesc& d) {
        board = &d;
        hwName = std::string(d.id) + " (simulated)";
        hw = boards::makeHardwareInfo(d, hwName.c_str());
        std::memset(raw, 0, sizeof raw);
        std::memset(pads, 0, sizeof pads);
        for (auto& p : encPress) p = false;
        reboot();
    }

    // A reboot: time, outputs and queues start again; files and the physical position
    // of the controls stay as they are.
    void reboot() {
        timeUs = 0;
        for (auto& s : encSteps) s = 0;
        std::memset(leds, 0, sizeof leds);
        ledShows = 0;
        for (auto& d : displays) d.reset();
        sent.clear();
        incoming.clear();
        sysexAsm.reset();
        sysexIn.clear();
        sysexOut.clear();
        logs.clear();
    }

    const HardwareInfo& info() const override { return hw; }
    uint32_t micros() override { return uint32_t(timeUs); }
    uint32_t millis() override { return uint32_t(timeUs / 1000); }
    void poll() override {}
    uint16_t analogRaw(AnalogId a) override { return a < kMaxAnalog ? raw[a] : 0; }
    bool padPressed(PadId p) override { return p < kMaxPads && pads[p]; }
    int8_t encoderSteps(uint8_t e) override {
        if (e >= kMaxEncoders) return 0;
        int s = encSteps[e];
        if (s > 127) s = 127;
        if (s < -127) s = -127;
        encSteps[e] -= s;
        return int8_t(s);
    }
    bool encoderPressed(uint8_t e) override { return e < kMaxEncoders && encPress[e]; }
    void setLed(PadId p, Rgb c) override {
        if (p >= kMaxPads) return;
        leds[p * 3] = c.r;
        leds[p * 3 + 1] = c.g;
        leds[p * 3 + 2] = c.b;
    }
    void showLeds() override { ++ledShows; }
    Display& display(uint8_t i) override { return displays[i < kMaxDisplays ? i : 0]; }
    void flushDisplay(uint8_t i) override { displays[i < kMaxDisplays ? i : 0].flush(); }
    void midiSend(const MidiMsg& m) override {
        if (sent.size() >= 4096) sent.erase(sent.begin(), sent.begin() + 1024);   // JS stopped reading
        sent.push_back({millis(), uint8_t(m.type), m.channel, m.number, m.value});
    }
    bool midiReceive(MidiMsg& out) override {
        if (incoming.empty()) return false;
        out = incoming.front();
        incoming.pop_front();
        return true;
    }
    bool midiSendSysEx(const uint8_t* d, size_t n) override {
        if (!d || n < 2 || n > kMaxSysEx) return false;
        if (sysexOut.size() >= 256) sysexOut.erase(sysexOut.begin(), sysexOut.begin() + 64);   // JS stopped reading
        sysexOut.emplace_back(d, d + n);
        return true;
    }
    size_t midiReceiveSysEx(uint8_t* buf, size_t cap) override {
        if (sysexIn.empty()) return 0;
        std::vector<uint8_t> m = std::move(sysexIn.front());
        sysexIn.pop_front();
        if (m.size() > cap) return 0;
        std::memcpy(buf, m.data(), m.size());
        return m.size();
    }
    // Bytes from the host, as a board's USB driver would see them unpacked.
    void sysexBytes(const uint8_t* d, size_t n) {
        for (size_t i = 0; i < n; ++i) {
            const uint32_t bad = sysexAsm.oversize() + sysexAsm.truncated();
            if (sysexAsm.feed(d[i])) {
                if (sysexIn.size() < 1024) sysexIn.emplace_back(sysexAsm.data(), sysexAsm.data() + sysexAsm.size());
                else ++sysexDropped;
            }
            sysexDropped += sysexAsm.oversize() + sysexAsm.truncated() - bad;
        }
    }
    bool readFile(const char* path, std::string& out) override {
        auto it = files.find(path);
        if (it == files.end()) return false;
        out = it->second;
        return true;
    }
    bool writeFile(const char* path, const std::string& data) override {
        files[path] = data;
        return true;
    }
    bool removeFile(const char* path) override { return path && files.erase(path) > 0; }
    void log(const char* msg) override {
        if (logs.size() >= 1000) logs.erase(logs.begin(), logs.begin() + 200);
        logs.push_back(msg ? msg : "");
    }
};

// ------------------------------------------------------------------------------ helpers
std::string jsonEscape(const std::string& s) {
    std::string o;
    o.reserve(s.size() + 2);
    o += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) {
                    char b[8];
                    std::snprintf(b, sizeof b, "\\u%04x", c);
                    o += b;
                } else {
                    o += char(c);
                }
        }
    }
    o += '"';
    return o;
}

std::string jsonList(const std::vector<std::string>& v) {
    std::string o = "[";
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) o += ',';
        o += jsonEscape(v[i]);
    }
    return o + "]";
}

// The simulated device.
struct Sim {
    WebHal hal;
    std::unique_ptr<App> app;
    std::vector<std::string> warnings;
    bool loaded = false;   // config.json present and accepted
};

Sim* gSim = nullptr;
std::string gRet;   // backing store for returned strings

const char* ret(std::string s) {
    gRet = std::move(s);
    return gRet.c_str();
}

Sim& sim() {
    if (!gSim) gSim = new Sim();
    return *gSim;
}

}  // namespace web
}  // namespace density

using namespace density;
using namespace density::web;

// ------------------------------------------------------------------------------ C API

// Validation only: the firmware's own loadConfig + configWarnings on the simulated board.
// Returns JSON: {"ok":true|false,"error":"...","warnings":[...],"name":"...","banks":n}
API const char* dm_validate(const char* json) {
    const HardwareInfo& hw = sim().hal.info();   // the board chosen with dm_set_board
    static Config cfg;   // large (about 40 kB); keep it off the stack
    std::string err;
    const bool ok = loadConfig(json ? json : "", hw, cfg, err);
    std::vector<std::string> warn;
    if (ok) warn = configWarnings(cfg, hw);
    std::string out = "{\"ok\":";
    out += ok ? "true" : "false";
    out += ",\"error\":" + jsonEscape(err);
    out += ",\"warnings\":" + jsonList(warn);
    out += ",\"name\":" + jsonEscape(ok ? cfg.name : "");
    out += ",\"banks\":" + std::to_string(ok ? cfg.numBanks : 0);
    out += "}";
    return ret(out);
}

// Choose the simulated board by id ("density_proto", "density_large_b3"); call before
// dm_boot. Stops the device and clears its simulated flash (a config for one board is not
// meant for the other). Returns 1, or 0 for an unknown id (the board is then unchanged).
API int dm_set_board(const char* id) {
    const boards::BoardDesc* d = boards::find(id);
    if (!d) return 0;
    Sim& s = sim();
    s.app.reset();
    s.hal.files.clear();
    s.hal.setBoard(*d);
    s.warnings.clear();
    s.loaded = false;
    return 1;
}

// The boards this build knows, as JSON: [{"id":..., "title":...}, ...]
API const char* dm_boards() {
    std::string o = "[";
    for (const boards::BoardDesc* d : boards::kAll) {
        if (o.size() > 1) o += ',';
        o += "{\"id\":" + jsonEscape(d->id) + ",\"title\":" + jsonEscape(d->title) + "}";
    }
    return ret(o + "]");
}

// Files on the simulated flash. They survive dm_boot.
API void dm_file_write(const char* path, const char* data) {
    if (path) sim().hal.files[path] = data ? data : "";
}
API int dm_file_exists(const char* path) {
    return path && sim().hal.files.count(path) ? 1 : 0;
}
API const char* dm_file_read(const char* path) {
    auto& f = sim().hal.files;
    auto it = path ? f.find(path) : f.end();
    return ret(it == f.end() ? "" : it->second);
}
API void dm_file_remove(const char* path) {
    if (path) sim().hal.files.erase(path);
}
API const char* dm_file_list() {   // one path per line
    std::string out;
    for (auto& kv : sim().hal.files) out += kv.first + "\n";
    return ret(out);
}

// Start (or restart) the device: like power-on. Reads /config.json, /cal.json and
// /settings.json from the simulated flash, exactly as the board does.
API void dm_boot() {
    Sim& s = sim();
    s.app.reset();
    s.hal.reboot();
    s.app.reset(new App(s.hal));
    s.app->setup();
    s.warnings.clear();
    s.loaded = s.app->message().empty();
    if (s.loaded) s.warnings = configWarnings(s.app->config(), s.hal.info());
}

// Convenience: write /config.json (or remove it if json is null) and boot.
API void dm_boot_with_config(const char* json) {
    if (json) dm_file_write(App::kConfigPath, json);
    else dm_file_remove(App::kConfigPath);
    dm_boot();
}

// Run the main loop for `ms` milliseconds of virtual time, `loopsPerMs` passes per ms.
API void dm_step(int ms, int loopsPerMs) {
    Sim& s = sim();
    if (!s.app) return;
    if (loopsPerMs < 1) loopsPerMs = 1;
    const uint32_t dt = 1000 / uint32_t(loopsPerMs);
    for (int i = 0; i < ms; ++i)
        for (int k = 0; k < loopsPerMs; ++k) {
            s.hal.timeUs += dt;
            s.app->loop();
        }
}

API uint32_t dm_millis() { return sim().hal.millis(); }

// Inputs.
API void dm_set_analog(int a, int raw) {
    if (a >= 0 && a < kMaxAnalog) sim().hal.raw[a] = uint16_t(raw < 0 ? 0 : raw > 4095 ? 4095 : raw);
}
API int dm_get_analog(int a) { return (a >= 0 && a < kMaxAnalog) ? sim().hal.raw[a] : 0; }
API void dm_set_pad(int p, int down) {
    if (p >= 0 && p < kMaxPads) sim().hal.pads[p] = down != 0;
}
API void dm_encoder_turn(int enc, int steps) {
    if (enc >= 0 && enc < kMaxEncoders) sim().hal.encSteps[enc] += steps;
}
API void dm_set_encoder_pressed(int enc, int down) {
    if (enc >= 0 && enc < kMaxEncoders) sim().hal.encPress[enc] = down != 0;
}

// MIDI from the host to the device. type: 1 = CC, 2 = note; channel 1..16.
API void dm_midi_in(int type, int channel, int number, int value) {
    MidiMsg m;
    m.type = type == 1 ? MidiType::CC : type == 2 ? MidiType::Note : MidiType::None;
    m.channel = uint8_t(channel);
    m.number = uint8_t(number);
    m.value = uint8_t(value);
    sim().hal.incoming.push_back(m);
}

// MIDI the device sent: an array of 8-byte records {uint32 ms, type, channel, number, value}.
API int dm_midi_out_count() { return int(sim().hal.sent.size()); }
API const void* dm_midi_out_ptr() { return sim().hal.sent.data(); }
API void dm_midi_out_clear() { sim().hal.sent.clear(); }

// LEDs: numPads x {r, g, b}, linear, as the core set them (before gamma and current cap).
API const uint8_t* dm_leds_ptr() { return sim().hal.leds; }
API uint32_t dm_led_shows() { return sim().hal.ledShows; }

// Displays: 128 x 64 bytes, 0 or 1, row by row; what was last flushed to the glass.
API const uint8_t* dm_fb_ptr(int i) { return sim().hal.displays[(i >= 0 && i < kMaxDisplays) ? i : 0].glass; }
API uint32_t dm_fb_flushes(int i) { return sim().hal.displays[(i >= 0 && i < kMaxDisplays) ? i : 0].flushes; }

// Log lines since the last clear, joined with '\n'.
API const char* dm_log_take() {
    std::string out;
    for (auto& l : sim().hal.logs) out += l + "\n";
    sim().hal.logs.clear();
    return ret(out);
}

// The load result of the last boot: "" when /config.json loaded, otherwise the message the
// device shows (the loader's error, or "No config.json: using defaults").
API const char* dm_message() { return ret(sim().app ? sim().app->message() : std::string()); }
API const char* dm_warnings() { return ret(jsonList(sim().warnings)); }

// Current state, as JSON: bank, banks, and per analog control the engine's view.
API const char* dm_state() {
    Sim& s = sim();
    if (!s.app) return ret("null");
    const Config& c = s.app->config();
    Engine& e = s.app->engine();
    const HardwareInfo& hw = s.hal.info();
    std::string o = "{\"bank\":" + std::to_string(e.bank());
    o += ",\"name\":" + jsonEscape(c.name);
    o += ",\"banks\":[";
    for (uint8_t b = 0; b < c.numBanks; ++b) {
        if (b) o += ',';
        char buf[32];
        std::snprintf(buf, sizeof buf, "%g", double(c.banks[b].hue));
        o += "{\"name\":" + jsonEscape(c.banks[b].name) + ",\"hue\":" + buf + "}";
    }
    o += "],\"analog\":[";
    for (uint8_t a = 0; a < hw.numAnalog(); ++a) {
        AnalogState st = e.analog(a);
        char buf[160];
        std::snprintf(buf, sizeof buf, "%s{\"pos\":%.4f,\"stored\":%.4f,\"picked\":%s,\"dir\":%d,\"moving\":%s}",
                      a ? "," : "", double(st.position), double(st.stored), st.pickedUp ? "true" : "false",
                      int(st.direction), st.moving ? "true" : "false");
        o += buf;
    }
    o += "],\"pads\":[";
    for (uint8_t p = 0; p < hw.numPads; ++p) {
        PadState ps = e.pad(p);
        o += p ? "," : "";
        o += ps.on ? "1" : "0";
    }
    o += "],\"page\":" + std::to_string(s.app->ui().pageIndex());
    o += ",\"editing\":";
    o += s.app->ui().editing() ? "true" : "false";
    o += ",\"bootAnim\":";
    o += s.app->bootAnimationActive() ? "true" : "false";
    o += "}";
    return ret(o);
}

// ------------------------------------------------------------------------------ following a board
// The simulator can follow a real board: every CC or note the board sends is looked up
// here, against the simulated device's own configuration and state (the core's tables:
// Config::analog / Config::pads, Engine::bank, Engine::pad, Engine::calibration), and the
// answer tells the page which on-screen control to move or press so the simulated device
// ends up where the board is. Nothing about the mapping is repeated in JavaScript.
//
// dm_follow(type, channel, number, value) -> JSON
//   {"ok":true,"kind":"analog","id":a,"name":"knob3","bank":b,"switchBank":bool,"raw":r}
//       move analog control a so that it reads raw r (position value/127 in that bank,
//       inverted if the binding is, through the control's current end stops)
//   {"ok":true,"kind":"pad","id":p,"name":"pad17","bank":b,"switchBank":bool,"op":"press"|"release"|"tap"|"none","why":"..."}
//       press = hold the pad down (momentary on), release = let go (momentary off),
//       tap = press and release (toggle that must change, bank pad), none = already there
//   {"ok":false,"why":"..."}   not followable: no binding has this address, more than one
//       does in the current bank, or it matches only bindings in several other banks
// switchBank: the address belongs only to bank `bank`, not the current one, so the board
// must be in that bank: the page calls dm_set_bank(bank), then asks again (the answer for a
// toggle pad depends on its state in that bank).
namespace density {
namespace web {
struct FollowHit {
    bool pad;
    uint8_t id;
    BankId bank;
};

std::string followName(const HardwareInfo& hw, const FollowHit& h) {
    return h.pad ? padName(h.id) : analogName(hw, h.id);
}
}  // namespace web
}  // namespace density

API const char* dm_follow(int type, int channel, int number, int value) {
    Sim& s = sim();
    if (!s.app) return ret("{\"ok\":false,\"why\":\"the simulated device is not running\"}");
    const Config& cfg = s.app->config();
    Engine& e = s.app->engine();
    const HardwareInfo& hw = s.hal.info();
    const MidiType t = type == 1 ? MidiType::CC : type == 2 ? MidiType::Note : MidiType::None;
    if (t == MidiType::None) return ret("{\"ok\":false,\"why\":\"only CC and note messages are followed\"}");
    const uint8_t v = uint8_t(value < 0 ? 0 : value > 127 ? 127 : value);
    const uint8_t nBanks = cfg.numBanks < 1 ? 1 : cfg.numBanks;
    const BankId cur = e.bank();
    auto same = [&](const MidiAddress& a) {
        return a.type == t && a.channel == channel && a.number == number;
    };

    // Every binding with this address: in the current bank, and in the others.
    std::vector<FollowHit> here, other;
    for (BankId b = 0; b < nBanks; ++b) {
        auto& list = b == cur ? here : other;
        for (AnalogId a = 0; a < hw.numAnalog(); ++a)
            if (same(cfg.analog[a][b].addr)) list.push_back({false, a, b});
        for (PadId p = 0; p < hw.numPads; ++p)
            if (same(cfg.pads[p][b].addr)) list.push_back({true, p, b});
    }
    auto names = [&](const std::vector<FollowHit>& l) {
        std::string o;
        for (size_t i = 0; i < l.size() && i < 4; ++i) {
            if (i) o += ", ";
            o += followName(hw, l[i]) + " (bank " + std::to_string(l[i].bank + 1) + ")";
        }
        if (l.size() > 4) o += ", ...";
        return o;
    };

    FollowHit hit{};
    bool switchBank = false;
    if (here.size() == 1) {
        hit = here[0];
    } else if (here.size() > 1) {
        return ret("{\"ok\":false,\"why\":" + jsonEscape("ambiguous: " + names(here) + " all send this in the current bank") + "}");
    } else if (other.empty()) {
        return ret("{\"ok\":false,\"why\":\"no control or pad sends this\"}");
    } else {
        // Not in the current bank: follow only if exactly one control in one bank sends it.
        if (other.size() > 1)
            return ret("{\"ok\":false,\"why\":" + jsonEscape("not in the current bank, and ambiguous: " + names(other)) + "}");
        hit = other[0];
        switchBank = true;
    }

    std::string o = "{\"ok\":true,\"kind\":";
    o += hit.pad ? "\"pad\"" : "\"analog\"";
    o += ",\"id\":" + std::to_string(hit.id);
    o += ",\"name\":" + jsonEscape(followName(hw, hit));
    o += ",\"bank\":" + std::to_string(hit.bank);
    o += ",\"switchBank\":";
    o += switchBank ? "true" : "false";

    if (!hit.pad) {
        // The board sent value v from position v/127 in that bank's direction.
        const AnalogBinding& ab = cfg.analog[hit.id][hit.bank];
        float x = float(v) / 127.0f;
        if (ab.invert) x = 1.0f - x;
        const AnalogCal c = e.calibration(hit.id);
        int raw = int(float(c.rawMin) + x * (float(c.rawMax) - float(c.rawMin)) + (c.rawMax >= c.rawMin ? 0.5f : -0.5f));
        raw = raw < 0 ? 0 : raw > 4095 ? 4095 : raw;
        o += ",\"raw\":" + std::to_string(raw) + "}";
        return ret(o);
    }

    const PadBinding& pb = cfg.pads[hit.id][hit.bank];
    const char* op = "none";
    std::string why;
    switch (pb.action) {
        case PadAction::Momentary:
            op = v != pb.offValue ? "press" : "release";
            if (pb.onValue == pb.offValue) op = "tap";
            break;
        case PadAction::Toggle: {
            const bool want = v != pb.offValue;
            if (switchBank) op = "tap";   // the page switches bank and asks again before acting
            else if (e.pad(hit.id).on == want) why = want ? "already on" : "already off";
            else op = "tap";
            break;
        }
        case PadAction::BankSelect:
        case PadAction::BankNext:
        case PadAction::BankPrev:
            op = v == pb.onValue ? "tap" : "none";
            if (v != pb.onValue) why = "bank pads send only on press";
            break;
        case PadAction::None:
            why = "this pad does nothing";
            break;
    }
    o += ",\"op\":\"";
    o += op;
    o += "\",\"why\":" + jsonEscape(why) + "}";
    return ret(o);
}

// Set the simulated device's bank (0-based), as the board's bank page or a bank pad would.
// Used when following a board whose bank changed without a MIDI message. Returns the bank.
API int dm_set_bank(int b) {
    Sim& s = sim();
    if (!s.app) return 0;
    if (b >= 0 && b < 256) s.app->engine().setBank(BankId(b));
    return s.app->engine().bank();
}

API const char* dm_hw_info() {
    const HardwareInfo& hw = sim().hal.info();
    const boards::BoardDesc& bd = *sim().hal.board;
    std::string o = "{\"name\":" + jsonEscape(hw.name);
    o += ",\"id\":" + jsonEscape(bd.id);
    o += ",\"title\":" + jsonEscape(bd.title);
    o += ",\"litPads\":" + std::to_string(bd.numLitPads);
    o += ",\"knobs\":" + std::to_string(hw.numKnobs);
    o += ",\"faders\":" + std::to_string(hw.numFaders);
    o += ",\"pedals\":" + std::to_string(hw.numPedals);
    o += ",\"pads\":" + std::to_string(hw.numPads);
    o += ",\"encoders\":" + std::to_string(hw.numEncoders);
    o += ",\"displays\":" + std::to_string(hw.numDisplays);
    o += ",\"displayWidth\":" + std::to_string(kW);
    o += ",\"displayHeight\":" + std::to_string(kH);
    o += ",\"padUnder\":[";
    for (uint8_t a = 0; a < hw.numAnalog(); ++a) {
        if (a) o += ',';
        o += hw.padUnder[a] == kNone ? "null" : std::to_string(hw.padUnder[a]);
    }
    o += "],\"maxBanks\":" + std::to_string(kMaxBanks);
    o += "}";
    return ret(o);
}

// ------------------------------------------------------------------------------ SysEx (LIVE_SYSEX.md)
// Bytes from the host to the device (a whole message, or any piece of a stream: they go
// through the same reassembly as on the board). Real-time bytes inside are ignored.
API void dm_sysex_in(const uint8_t* bytes, int n) {
    if (bytes && n > 0) sim().hal.sysexBytes(bytes, size_t(n));
}

// SysEx the device sent since the last call, as JSON: [[240,125,...,247], ...]. Clears them.
API const char* dm_sysex_out_take() {
    auto& out = sim().hal.sysexOut;
    std::string o = "[";
    for (size_t i = 0; i < out.size(); ++i) {
        o += i ? ",[" : "[";
        for (size_t k = 0; k < out[i].size(); ++k) {
            if (k) o += ',';
            o += std::to_string(out[i][k]);
        }
        o += ']';
    }
    out.clear();
    return ret(o + "]");
}

namespace {
const char* kKindNames[] = {"title", "group", "control", "pad"};
std::string describeSysEx(const uint8_t* d, size_t n) {
    live::Message m;
    switch (live::decode(d, n, m)) {
        case live::Decoded::NotOurs: return "{\"ours\":false}";
        case live::Decoded::OtherVersion: return "{\"ours\":true,\"ok\":false,\"why\":\"another protocol version\"}";
        case live::Decoded::Unknown: return "{\"ours\":true,\"ok\":false,\"why\":\"unknown command\"}";
        case live::Decoded::Malformed: return "{\"ours\":true,\"ok\":false,\"why\":\"malformed\"}";
        case live::Decoded::Ok: break;
    }
    std::string o = "{\"ours\":true,\"ok\":true,\"command\":";
    switch (m.command) {
        case live::kLabel:
            o += "\"label\",\"bank\":" + std::to_string(m.bank) + ",\"kind\":\"" + kKindNames[int(m.kind)] +
                 "\",\"index\":" + std::to_string(m.index) + ",\"group\":" + std::to_string(m.group) +
                 ",\"text\":" + jsonEscape(m.text);
            break;
        case live::kValue:
            o += "\"value\",\"bank\":" + std::to_string(m.bank) + ",\"control\":" + std::to_string(m.index) +
                 ",\"text\":" + jsonEscape(m.text);
            break;
        case live::kClear: o += "\"clear\""; break;
        case live::kHello: o += "\"hello\",\"name_chars\":" + std::to_string(m.nameChars); break;
        default: o += "\"?\""; break;
    }
    return o + "}";
}
}  // namespace

// What a SysEx message means in the labels protocol, as JSON, for the MIDI monitor:
// {"ours":false} | {"ours":true,"ok":false,"why":...} | {"ours":true,"ok":true,"command":"label",...}
API const char* dm_sysex_describe(const uint8_t* bytes, int n) {
    return ret(describeSysEx(bytes, n > 0 ? size_t(n) : 0));
}

// A test label or value, typed on the page, encoded by the firmware's own live_protocol.h and
// handed to the device as if Live had sent it. kind: 0 title, 1 group, 2 control, 3 pad;
// group 127 = none. Returns the bytes as JSON (for the MIDI monitor), "" if out of range.
API const char* dm_test_label(int bank, int kind, int index, int group, const char* text) {
    if (bank < 0 || bank > 127 || kind < 0 || kind >= live::kNumKinds || index < 0 || index > 127 || group < 0 ||
        group > 127)
        return ret("");
    uint8_t b[kMaxSysEx];
    size_t n = live::encodeLabel(b, sizeof b, uint8_t(bank), live::Kind(kind), uint8_t(index), uint8_t(group), text);
    sim().hal.sysexBytes(b, n);
    std::string o = "[";
    for (size_t k = 0; k < n; ++k) o += (k ? "," : "") + std::to_string(b[k]);
    return ret(o + "]");
}
API const char* dm_test_value(int bank, int control, const char* text) {
    if (bank < 0 || bank > 127 || control < 0 || control > 127) return ret("");
    uint8_t b[kMaxSysEx];
    size_t n = live::encodeValue(b, sizeof b, uint8_t(bank), uint8_t(control), text);
    sim().hal.sysexBytes(b, n);
    std::string o = "[";
    for (size_t k = 0; k < n; ++k) o += (k ? "," : "") + std::to_string(b[k]);
    return ret(o + "]");
}
API const char* dm_test_clear() {
    uint8_t b[8];
    size_t n = live::encodeClear(b, sizeof b);
    sim().hal.sysexBytes(b, n);
    std::string o = "[";
    for (size_t k = 0; k < n; ++k) o += (k ? "," : "") + std::to_string(b[k]);
    return ret(o + "]");
}

// The device's side of the protocol since boot, as JSON:
// {"enabled":bool,"heard":bool,"hellos":n,"received":n,"ignored":n,"dropped":n,"active":bool,"shown":id|-1,"bytes":n}
API const char* dm_live() {
    Sim& s = sim();
    if (!s.app) return ret("null");
    LiveLink& l = s.app->live();
    const LiveView& v = s.app->ui().liveView();
    std::string o = "{\"enabled\":";
    o += l.enabled() ? "true" : "false";
    o += ",\"heard\":";
    o += l.heard() ? "true" : "false";
    o += ",\"hellos\":" + std::to_string(l.hellosSent());
    o += ",\"received\":" + std::to_string(l.received());
    o += ",\"ignored\":" + std::to_string(l.ignored());
    o += ",\"dropped\":" + std::to_string(s.hal.sysexDropped);
    o += ",\"active\":";
    o += v.active() ? "true" : "false";
    o += ",\"shown\":" + std::to_string(v.shown() == kNone ? -1 : int(v.shown()));
    o += ",\"bytes\":" + std::to_string(l.labels().bytes());
    return ret(o + "}");
}
