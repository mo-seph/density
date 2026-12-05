#include "ui_pages.h"
#include "ui_calibration.h"
#include "ui_text.h"
#include <cstdio>
#include <cstring>

namespace density {

using namespace ui;

namespace {
constexpr int16_t kRow = 9;          // size-1 line pitch used in lists
constexpr uint16_t kUnpluggedRaw = 64; // a max below this means nothing is connected
constexpr uint32_t kNoteMs = 2500;   // how long a calibration note stays up

const char* bankName(const Config& c, BankId b) {
    return b < c.numBanks && b < kMaxBanks ? c.banks[b].name.c_str() : "";
}

// "CC 18 ch 1", "Note 36 ch 10", or "no MIDI" for a binding that sends nothing.
void formatAddress(const MidiAddress& m, char* out, size_t n) {
    switch (m.type) {
        case MidiType::CC: snprintf(out, n, "CC %u ch %u", m.number, m.channel); break;
        case MidiType::Note: snprintf(out, n, "Note %u ch %u", m.number, m.channel); break;
        default: snprintf(out, n, "no MIDI"); break;
    }
}
}  // namespace

// ---------------------------------------------------------------- Banks

void BanksPage::onTurn(int steps) {
    const Config& c = e_.config();
    int b = static_cast<int>(e_.bank()) + steps;
    if (b < 0) b = 0;
    if (b > c.numBanks - 1) b = c.numBanks - 1;
    if (b != e_.bank()) e_.setBank(static_cast<BankId>(b));
}

uint32_t BanksPage::contentKey() const {
    const Config& c = e_.config();
    uint32_t h = hashAdd(kHashSeed, e_.bank());
    h = hashAdd(h, c.numBanks);
    for (uint8_t b = 0; b < c.numBanks && b < kMaxBanks; ++b) h = hashStr(h, c.banks[b].name.c_str());
    return h;
}

void BanksPage::draw(Display& d, int16_t height) const {
    const Config& c = e_.config();
    const int16_t w = d.width();
    char buf[32];
    BankId cur = e_.bank();
    fitText(buf, sizeof buf, bankName(c, cur), w / 12);
    d.text(0, 0, buf, 2);
    d.hline(0, 17, w);

    uint8_t n = c.numBanks < kMaxBanks ? c.numBanks : kMaxBanks;
    bool twoCols = n > 4;
    int16_t colW = twoCols ? w / 2 : w;
    size_t colChars = static_cast<size_t>(colW / 6) - (twoCols ? 1 : 0);  // one space between columns
    for (uint8_t b = 0; b < n; ++b) {
        int16_t col = twoCols ? b / 4 : 0, row = twoCols ? b % 4 : b;
        int16_t y = 20 + row * kRow;
        if (y + 8 > height) continue;
        char label[32];
        snprintf(label, sizeof label, "%u %s", b + 1u, c.banks[b].name.c_str());
        fitText(buf, sizeof buf, label, colChars);
        // pad so the highlight is a full-width bar
        size_t len = strlen(buf);
        while (len < colChars && len + 1 < sizeof buf) buf[len++] = ' ';
        buf[len] = 0;
        d.text(col * colW, y, buf, 1, b == cur);
    }
}

// ---------------------------------------------------------------- Levels

uint8_t LevelsPage::count() const {
    uint8_t n = hal_.info().numAnalog();
    return n < kMaxAnalog ? n : kMaxAnalog;
}

void LevelsPage::tick(uint32_t) {
    if (last_ != kNone && last_ < count() && e_.analog(last_).moving) return;
    for (AnalogId a = 0; a < count(); ++a)
        if (e_.analog(a).moving) { last_ = a; return; }
}

uint32_t LevelsPage::contentKey() const {
    uint32_t h = hashAdd(kHashSeed, e_.bank());
    h = hashAdd(h, last_);
    if (last_ != kNone && last_ < count() && e_.bank() < kMaxBanks) {
        const MidiAddress& m = e_.config().analog[last_][e_.bank()].addr;
        h = hashAdd(h, static_cast<uint32_t>(m.type) | (m.channel << 8) | (m.number << 16));
    }
    for (AnalogId a = 0; a < count(); ++a) {
        AnalogState s = e_.analog(a);
        uint32_t v = to7(s.stored) | (s.pickedUp ? 0x100u : 0u);
        if (!s.pickedUp) v |= static_cast<uint32_t>(to7(s.position)) << 16;
        h = hashAdd(h, v);
    }
    return h;
}

void LevelsPage::draw(Display& d, int16_t height) const {
    const HardwareInfo& hw = hal_.info();
    const int16_t w = d.width();
    char buf[32];

    // Top line: the last touched control and its value, or the bank name. Under it, in small
    // text, the MIDI address that control sends on in the current bank.
    if (last_ != kNone && last_ < count()) {
        char name[16];
        controlName(hw, last_, name, sizeof name);
        fitText(buf, sizeof buf, name, 7);
        d.text(0, 0, buf, 2);
        snprintf(buf, sizeof buf, "%3u", to7(e_.analog(last_).stored));
        d.text(w - 36, 0, buf, 2);
        BankId b = e_.bank();
        MidiAddress none;
        formatAddress(b < kMaxBanks ? e_.config().analog[last_][b].addr : none, buf, sizeof buf);
        d.text(0, 17, buf);
    } else {
        fitText(buf, sizeof buf, bankName(e_.config(), e_.bank()), w / 12);
        d.text(0, 0, buf, 2);
    }

    // Bars: knobs, then faders, then pedals, with a gap between groups.
    const uint8_t n = count();
    if (n == 0) return;
    const int16_t top = 26, bottom = height - 3;   // bars occupy rows top..bottom
    const int16_t H = bottom - top + 1;
    if (H < 4) return;
    const int16_t kGroupGap = 4;
    int16_t gaps = (hw.numFaders > 0 && hw.numKnobs > 0) + (hw.numPedals > 0 && n > hw.numPedals);
    int16_t slot = (w - gaps * kGroupGap) / n;
    if (slot > 7) slot = 7;
    if (slot < 2) slot = 2;
    const int16_t bw = slot > 3 ? slot - 2 : slot - 1;

    int16_t x = 0;
    AnalogKind prev = hw.kindOf(0);
    for (AnalogId a = 0; a < n; ++a) {
        AnalogKind k = hw.kindOf(a);
        if (k != prev) { x += kGroupGap; prev = k; }
        AnalogState s = e_.analog(a);
        int16_t fh = static_cast<int16_t>(to7(s.stored) * H / 127);
        if (s.pickedUp) {
            if (fh > 0) d.rect(x, bottom - fh + 1, bw, fh, true);
        } else {
            if (fh > 0) d.rect(x, bottom - fh + 1, bw, fh, false);
            int16_t ty = bottom - static_cast<int16_t>(to7(s.position) * (H - 1) / 127);
            int16_t tx = x > 0 ? x - 1 : 0;
            d.hline(tx, ty, bw + 2);
        }
        if (a == last_) d.hline(x, bottom + 2, bw);   // underline the control named at the top
        x += slot;
    }
}

// ---------------------------------------------------------------- Pedal calibration

AnalogId CalibrationPage::analogId(uint8_t pedal) const {
    const HardwareInfo& hw = hal_.info();
    return static_cast<AnalogId>(hw.numKnobs + hw.numFaders + pedal);
}

const char* CalibrationPage::editHint() const {
    return running_ ? "push:save hold:cancel" : "push:start hold:back";
}

void CalibrationPage::setNote(const char* s) {
    fitText(note_, sizeof note_, s, 21);
    noteOn_ = true;
    noteUntil_ = now_ + kNoteMs;
}

void CalibrationPage::onEnter() {
    running_ = false;
    noteOn_ = false;
    if (sel_ >= hal_.info().numPedals) sel_ = 0;
}

void CalibrationPage::onLeave() {
    if (running_) stop();
}

void CalibrationPage::stop() {
    e_.suspend(analogId(sel_), false);
    running_ = false;
}

void CalibrationPage::onTurn(int steps) {
    if (running_) return;
    int n = hal_.info().numPedals;
    int s = sel_ + steps;
    if (s < 0) s = 0;
    if (s > n - 1) s = n - 1;
    sel_ = static_cast<uint8_t>(s < 0 ? 0 : s);
}

PageResult CalibrationPage::onPress() {
    AnalogId a = analogId(sel_);
    if (!running_) {
        e_.suspend(a, true);
        running_ = true;
        raw_ = e_.analog(a).rawSmooth;   // spikes removed: one glitch must not become an end stop
        min_ = max_ = raw_;
        noteOn_ = false;
        return PageResult::Stay;
    }
    if (max_ < kUnpluggedRaw) { setNote("No signal: plugged in?"); return PageResult::Stay; }
    if (max_ - min_ < kMinCalRange) { setNote("Too small: move more"); return PageResult::Stay; }
    // Pull the end stops in by 2% so the pedal reliably reaches 0 and 127.
    uint16_t margin = static_cast<uint16_t>((max_ - min_) / 50);
    AnalogCal c;
    c.rawMin = static_cast<uint16_t>(min_ + margin);
    c.rawMax = static_cast<uint16_t>(max_ - margin);
    e_.setCalibration(a, c);
    cal_[sel_] = c;
    calSet_[sel_] = true;
    bool ok = save();
    stop();
    char msg[24];
    snprintf(msg, sizeof msg, ok ? "Pedal %u saved" : "Pedal %u: save failed", sel_ + 1u);
    setNote(msg);
    return PageResult::Stay;
}

PageResult CalibrationPage::onLongPress() {
    if (!running_) return PageResult::Leave;
    stop();
    setNote("Cancelled");
    return PageResult::Stay;
}

void CalibrationPage::tick(uint32_t nowMs) {
    now_ = nowMs;
    if (noteOn_ && static_cast<int32_t>(nowMs - noteUntil_) >= 0) noteOn_ = false;
    if (running_) {
        raw_ = e_.analog(analogId(sel_)).rawSmooth;
        if (raw_ < min_) min_ = raw_;
        if (raw_ > max_) max_ = raw_;
    }
}

bool CalibrationPage::save() {
    const HardwareInfo& hw = hal_.info();
    uint8_t n = hw.numPedals;
    AnalogCal cals[kMaxAnalog];
    bool set[kMaxAnalog];
    for (uint8_t i = 0; i < n && i < kMaxAnalog; ++i) {
        set[i] = calSet_[i];
        cals[i] = calSet_[i] ? cal_[i] : e_.config().cal[analogId(i)];
    }
    return hal_.writeFile(kCalibrationPath, formatCalibration(cals, set, n));
}

bool CalibrationPage::load() {
    std::string text;
    if (!hal_.readFile(kCalibrationPath, text)) return false;
    uint8_t n = hal_.info().numPedals;
    AnalogCal cals[kMaxAnalog];
    bool set[kMaxAnalog];
    if (!parseCalibration(text, cals, set, n)) return false;
    for (uint8_t i = 0; i < n; ++i) {
        if (!set[i]) continue;
        e_.setCalibration(analogId(i), cals[i]);
        cal_[i] = cals[i];
        calSet_[i] = true;
    }
    return true;
}

uint32_t CalibrationPage::contentKey() const {
    uint32_t h = hashAdd(kHashSeed, running_ | (sel_ << 1));
    h = hashAdd(h, noteOn_);
    if (noteOn_) h = hashStr(h, note_);
    if (running_) {
        h = hashAdd(h, raw_ >> 2);
        h = hashAdd(h, min_ | (static_cast<uint32_t>(max_) << 16));
    } else {
        for (uint8_t i = 0; i < hal_.info().numPedals; ++i) {
            const AnalogCal& c = calSet_[i] ? cal_[i] : e_.config().cal[analogId(i)];
            h = hashAdd(h, c.rawMin | (static_cast<uint32_t>(c.rawMax) << 16));
        }
    }
    return h;
}

void CalibrationPage::draw(Display& d, int16_t height) const {
    const int16_t w = d.width();
    char buf[32];
    const uint8_t n = hal_.info().numPedals;
    if (n == 0) {
        d.text(0, 0, "Pedal cal", 2);
        d.text(0, 20, "No pedal inputs");
        return;
    }
    if (!running_) {
        d.text(0, 0, "Pedal cal", 2);
        for (uint8_t i = 0; i < n; ++i) {
            int16_t y = 20 + i * kRow;
            if (y + 8 > height - kRow) break;   // keep the last row for the note
            const AnalogCal& c = calSet_[i] ? cal_[i] : e_.config().cal[analogId(i)];
            snprintf(buf, sizeof buf, "Pedal %-2u %4u-%-4u ", i + 1u, c.rawMin, c.rawMax);
            d.text(0, y, buf, 1, i == sel_);
        }
        if (noteOn_) d.text(0, height - kRow, note_);
        return;
    }
    // Running: live raw value and bar, with the tracked min / max.
    snprintf(buf, sizeof buf, "Calibrate Pedal %u", sel_ + 1u);
    d.text(0, 0, buf);
    d.text(0, 14, "raw");
    snprintf(buf, sizeof buf, "%u", raw_);
    d.text(24, 10, buf, 2);
    d.text(0, 28, noteOn_ ? note_ : "Move full travel");
    const int16_t by = 38, bh = 8, inner = w - 2;
    d.rect(0, by, w, bh, false);
    int16_t fw = static_cast<int16_t>(static_cast<int32_t>(raw_) * inner / 4095);
    if (fw > 0) d.rect(1, by + 1, fw, bh - 2, true);
    if (max_ >= min_) {
        int16_t xl = 1 + static_cast<int16_t>(static_cast<int32_t>(min_) * (inner - 1) / 4095);
        int16_t xh = 1 + static_cast<int16_t>(static_cast<int32_t>(max_) * (inner - 1) / 4095);
        d.vline(xl, by - 2, 2); d.vline(xl, by + bh, 2);
        d.vline(xh, by - 2, 2); d.vline(xh, by + bh, 2);
        snprintf(buf, sizeof buf, "min %-4u  max %u", min_, max_);
        d.text(0, by + bh + 2, buf);
    }
}

// ---------------------------------------------------------------- Settings

namespace {
constexpr int16_t kSettingsTop = 20;      // first list line, under the size-2 title
constexpr size_t kValueCols = 8;          // value field at the right: "*" + up to 6 + room
}  // namespace

const char* SettingsPage::editHint() const {
    if (!s_ || sel_ >= s_->count()) return "hold:back";
    if (editing_) return "push:set hold:cancel";
    if (confirming_) return "push again to confirm";
    switch (s_->def(sel_).kind) {
        case SettingKind::Bool: return "push:toggle hold:back";
        case SettingKind::Choice: return "push:edit hold:back";
        case SettingKind::Action: return "push:run hold:back";
    }
    return "hold:back";
}

void SettingsPage::onEnter() {
    editing_ = confirming_ = false;
    if (s_ && sel_ >= s_->count()) sel_ = 0;
}

void SettingsPage::onLeave() { editing_ = confirming_ = false; }

void SettingsPage::onTurn(int steps) {
    if (!s_) return;
    if (editing_) {
        const SettingDef& d = s_->def(sel_);
        int v = pending_ + steps;
        if (v < d.minValue) v = d.minValue;
        if (v > d.maxValue) v = d.maxValue;
        pending_ = static_cast<int16_t>(v);
        return;
    }
    if (confirming_) {   // turning away cancels
        confirming_ = false;
        return;
    }
    int n = s_->count();
    int v = sel_ + steps;
    if (v > n - 1) v = n - 1;
    if (v < 0) v = 0;
    sel_ = static_cast<uint8_t>(v);
}

PageResult SettingsPage::onPress() {
    if (!s_ || sel_ >= s_->count()) return PageResult::Leave;
    const SettingDef& d = s_->def(sel_);
    switch (d.kind) {
        case SettingKind::Bool:
            s_->set(sel_, s_->value(sel_) ? 0 : 1);
            break;
        case SettingKind::Choice:
            if (!editing_) {
                pending_ = s_->value(sel_);
                editing_ = true;
            } else {
                s_->set(sel_, pending_);
                editing_ = false;
            }
            break;
        case SettingKind::Action:
            if (!confirming_) {
                confirming_ = true;
            } else {
                confirming_ = false;
                s_->run(sel_);
            }
            break;
    }
    return PageResult::Stay;
}

PageResult SettingsPage::onLongPress() {
    if (editing_ || confirming_) {   // cancel, stay on the page
        editing_ = confirming_ = false;
        return PageResult::Stay;
    }
    return PageResult::Leave;
}

uint32_t SettingsPage::contentKey() const {
    uint32_t h = hashAdd(kHashSeed, sel_ | (editing_ << 8) | (confirming_ << 9));
    if (!s_) return h;
    h = hashAdd(h, s_->version());
    h = hashAdd(h, static_cast<uint16_t>(pending_));
    return h;
}

void SettingsPage::draw(Display& d, int16_t height) const {
    d.text(0, 0, "Settings", 2);
    if (!s_ || s_->count() == 0) {
        d.text(0, kSettingsTop, "No settings");
        return;
    }
    const uint8_t n = s_->count();
    const size_t cols = static_cast<size_t>(d.width() / 6);
    int rows = (height - kSettingsTop + 1) / kRow;
    if (rows < 1) rows = 1;
    // Scroll just enough to keep the selection in view.
    if (sel_ < top_) top_ = sel_;
    if (sel_ >= top_ + rows) top_ = static_cast<uint8_t>(sel_ - rows + 1);
    if (top_ + rows > n) top_ = static_cast<uint8_t>(n > rows ? n - rows : 0);
    char buf[40], label[24], val[16], field[16];
    if (n > rows) {   // more lines than room: where we are, top right
        snprintf(buf, sizeof buf, "%u/%u", sel_ + 1u, unsigned(n));
        d.text(static_cast<int16_t>(d.width() - 6 * static_cast<int16_t>(strlen(buf))), 0, buf);
    }
    for (int r = 0; r < rows && top_ + r < n; ++r) {
        const uint8_t i = static_cast<uint8_t>(top_ + r);
        const SettingDef& def = s_->def(i);
        const bool isAction = def.kind == SettingKind::Action;
        fitText(label, sizeof label, def.label, isAction ? cols : Settings::kMaxLabel);
        field[0] = 0;
        if (!isAction) {
            const bool edit = editing_ && i == sel_;
            s_->valueText(i, edit ? pending_ : s_->value(i), val, sizeof val);
            char v6[8];
            fitText(v6, sizeof v6, val, 6);
            if (edit) snprintf(field, sizeof field, "[%s]", v6);
            else snprintf(field, sizeof field, "%s%s", s_->overridden(i) ? "*" : "", v6);
        }
        // label, padded, value at the right edge: one full-width line, so the highlight is a bar
        size_t fl = strlen(field), ll = strlen(label);
        if (fl > kValueCols) fl = kValueCols;
        size_t len = 0;
        for (; len < ll && len < cols && len + 1 < sizeof buf; ++len) buf[len] = label[len];
        while (len + fl < cols && len + 1 < sizeof buf) buf[len++] = ' ';
        for (size_t k = 0; k < fl && len + 1 < sizeof buf; ++k) buf[len++] = field[k];
        buf[len] = 0;
        d.text(0, static_cast<int16_t>(kSettingsTop + r * kRow), buf, 1, i == sel_);
    }
}

// ---------------------------------------------------------------- About

void AboutPage::setMessage(const char* s) {
    if (!s) s = "";
    // Longer than we keep: keep the end (from a word boundary), where the detail usually is.
    size_t n = strlen(s);
    if (n > kMaxMessage) {
        s += n - kMaxMessage;
        const char* sp = strchr(s, ' ');
        if (sp && sp[1]) s = sp + 1;
    }
    fitText(msg_, sizeof msg_, s, kMaxMessage);
    ++msgVersion_;
}

uint32_t AboutPage::contentKey() const {
    const Config& c = e_.config();
    uint32_t h = hashStr(kHashSeed, c.name.c_str());
    h = hashAdd(h, c.numBanks);
    return hashAdd(h, msgVersion_);
}

void AboutPage::draw(Display& d, int16_t height) const {
    const HardwareInfo& hw = hal_.info();
    const Config& c = e_.config();
    size_t cols = static_cast<size_t>(d.width() / 6);
    char buf[48], line[48];
    if (cols >= sizeof line) cols = sizeof line - 1;
    int16_t y = 0;
    auto put = [&](const char* s, bool inv = false) {
        if (y + 8 > height) return;
        fitText(line, sizeof line, s, cols);
        d.text(0, y, line, 1, inv);
        y += kRow;
    };
    const int rows = height >= 8 ? (height - 8) / kRow + 1 : 0;
    put(c.name.c_str(), true);

    // The message, wrapped at word boundaries: [start, length) of each line.
    constexpr int kMaxLines = 32;
    uint16_t start[kMaxLines], len[kMaxLines];
    int nLines = 0;
    if (msg_[0]) {
        const char* p = msg_;
        while (*p && nLines < kMaxLines) {
            size_t n = wrapLength(p, cols);
            start[nLines] = static_cast<uint16_t>(p - msg_);
            len[nLines] = static_cast<uint16_t>(n);
            ++nLines;
            p += n;
            while (*p == ' ') ++p;
        }
    }
    const int room = rows - 1;   // below the name
    const int first = nLines > room ? nLines - room : 0;   // too long: keep the end
    for (int i = first; i < nLines; ++i) {
        size_t n = len[i] < sizeof buf ? len[i] : sizeof buf - 1;
        memcpy(buf, msg_ + start[i], n);
        buf[n] = 0;
        put(buf);
    }

    snprintf(buf, sizeof buf, "Banks: %u", c.numBanks);
    put(buf);
    snprintf(buf, sizeof buf, "Board: %s", hw.name ? hw.name : "");
    put(buf);
    snprintf(buf, sizeof buf, "K%u F%u P%u Pad%u E%u D%u", hw.numKnobs, hw.numFaders, hw.numPedals,
             hw.numPads, hw.numEncoders, hw.numDisplays);
    put(buf);
    if (!msg_[0]) put("No messages");
}

// ---------------------------------------------------------------- Bank name (display 1)

uint32_t BankNameView::contentKey() const {
    const Config& c = e_.config();
    uint32_t h = hashAdd(kHashSeed, e_.bank() | (c.numBanks << 8));
    return hashStr(h, bankName(c, e_.bank()));
}

void BankNameView::draw(Display& d, int16_t height) const {
    const Config& c = e_.config();
    char buf[32];
    snprintf(buf, sizeof buf, "Bank %u/%u", e_.bank() + 1u, c.numBanks);
    d.text(0, 0, buf);
    // Name in large text on up to two lines.
    const size_t cols = static_cast<size_t>(d.width() / 12);
    const char* name = bankName(c, e_.bank());
    size_t n = wrapLength(name, cols);
    if (n >= sizeof buf) n = sizeof buf - 1;
    memcpy(buf, name, n);
    buf[n] = 0;
    d.text(0, 20, buf, 2);
    const char* rest = name + n;
    while (*rest == ' ') ++rest;
    if (*rest && 38 + 16 <= height) {
        fitText(buf, sizeof buf, rest, cols);
        d.text(0, 38, buf, 2);
    }
}

}  // namespace density
