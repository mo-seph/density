#include "ui_live.h"
#include "ui_text.h"
#include <cstdio>
#include <cstring>

namespace density {

using namespace ui;

namespace {
constexpr uint8_t kRows = 4;        // group lines under the title
constexpr int16_t kTitleH = 8;
}  // namespace

uint8_t LiveView::count() const {
    uint8_t n = hal_.info().numAnalog();
    return n < kMaxAnalog ? n : kMaxAnalog;
}

const char* LiveView::bankTitle(BankId b) const {
    const char* t = s_ ? s_->title(b) : "";
    if (t[0]) return t;
    const Config& c = e_.config();
    return b < c.numBanks && b < kMaxBanks ? c.banks[b].name.c_str() : "";
}

void LiveView::tick(uint32_t nowMs) {
    const BankId b = e_.bank();
    if (b != bank_) {   // a new bank: back to its names
        bank_ = b;
        cur_ = kNone;
    }
    if (!s_) return;
    if (cur_ != kNone && cur_ < count() && e_.analog(cur_).moving) {
        until_ = nowMs + kHoldMs;
        return;
    }
    for (AnalogId a = 0; a < count(); ++a) {
        if (e_.analog(a).moving) {
            cur_ = a;
            until_ = nowMs + kHoldMs;
            return;
        }
    }
    if (cur_ != kNone && static_cast<int32_t>(nowMs - until_) >= 0) cur_ = kNone;
}

uint32_t LiveView::contentKey() const {
    const BankId b = e_.bank();
    uint32_t h = hashAdd(kHashSeed, b | (static_cast<uint32_t>(cur_) << 8));
    if (!s_) return h;
    if (cur_ == kNone || cur_ >= count()) {
        h = hashStr(h, bankTitle(b));
        for (uint8_t g = 0; g < kRows; ++g) h = hashStr(h, s_->group(b, g));
        return h;
    }
    const uint8_t g = s_->controlGroup(b, cur_);
    h = hashStr(h, g != kNone ? s_->group(b, g) : bankTitle(b));
    h = hashStr(h, s_->control(b, cur_));
    h = hashStr(h, s_->value(b, cur_));
    AnalogState st = e_.analog(cur_);
    uint32_t v = to7(st.stored) | (st.pickedUp ? 0x100u : 0u);
    if (!st.pickedUp) v |= static_cast<uint32_t>(to7(st.position)) << 16;
    return hashAdd(h, v);
}

void LiveView::draw(Display& d, int16_t height) const {
    if (!s_) return;
    if (cur_ == kNone || cur_ >= count()) drawNames(d, height);
    else drawControl(d, height);
}

void LiveView::drawNames(Display& d, int16_t height) const {
    const BankId b = e_.bank();
    const size_t cols = static_cast<size_t>(d.width() / 6), bigCols = static_cast<size_t>(d.width() / 12);
    char buf[40];
    // Title: inverted, full width.
    fitText(buf, sizeof buf, bankTitle(b), cols);
    size_t len = strlen(buf);
    while (len < cols && len + 1 < sizeof buf) buf[len++] = ' ';
    buf[len] = 0;
    d.text(0, 0, buf, 1, true);
    // Groups, one per line. 14-pixel pitch: a large line's descenders are covered by the next
    // line, the letters themselves are whole.
    const int16_t pitch = static_cast<int16_t>((height - kTitleH) / kRows);
    for (uint8_t g = 0; g < kRows; ++g) {
        const char* name = s_->group(b, g);
        if (!name[0]) continue;
        const int16_t y = static_cast<int16_t>(kTitleH + g * pitch);
        if (strlen(name) <= bigCols && pitch >= 14) {
            d.text(0, y, name, 2);
        } else {
            fitText(buf, sizeof buf, name, cols);
            d.text(0, static_cast<int16_t>(y + (pitch - 8) / 2), buf, 1);
        }
    }
}

void LiveView::drawControl(Display& d, int16_t height) const {
    const BankId b = e_.bank();
    const HardwareInfo& hw = hal_.info();
    const int16_t w = d.width();
    const size_t cols = static_cast<size_t>(w / 6), bigCols = static_cast<size_t>(w / 12);
    const AnalogState st = e_.analog(cur_);
    const unsigned v7 = to7(st.stored);
    char buf[40], num[8];

    // Top line: what the control belongs to, and its value 0-127.
    const uint8_t g = s_->controlGroup(b, cur_);
    const char* top = g != kNone ? s_->group(b, g) : "";
    if (!top[0]) top = bankTitle(b);
    snprintf(num, sizeof num, "%3u", v7);
    fitText(buf, sizeof buf, top, cols > 4 ? cols - 4 : cols);
    d.text(0, 0, buf);
    d.text(static_cast<int16_t>(w - 18), 0, num);

    // Name and value text, large.
    const char* name = s_->control(b, cur_);
    char generic[16];
    if (!name[0]) {
        controlName(hw, cur_, generic, sizeof generic);
        name = generic;
    }
    fitText(buf, sizeof buf, name, bigCols);
    d.text(0, 10, buf, 2);
    const char* value = s_->value(b, cur_);
    if (value[0]) {
        fitText(buf, sizeof buf, value, bigCols);
        d.text(0, 30, buf, 2);
    } else {
        snprintf(buf, sizeof buf, "%u", v7);
        d.text(0, 30, buf, 2);
    }

    // Bar of the stored value; hollow with a tick at the knob while it waits for pickup.
    const int16_t by = static_cast<int16_t>(height - 10), bh = 8, inner = static_cast<int16_t>(w - 2);
    if (by < 46) return;
    d.rect(0, by, w, bh, false);
    const int16_t fw = static_cast<int16_t>(v7 * inner / 127);
    if (st.pickedUp) {
        if (fw > 0) d.rect(1, by + 1, fw, bh - 2, true);
    } else {
        if (fw > 2) d.rect(1, by + 2, fw, bh - 4, false);
        const int16_t tx = static_cast<int16_t>(1 + to7(st.position) * (inner - 1) / 127);
        d.vline(tx, by - 2, bh + 4);
    }
}

}  // namespace density
