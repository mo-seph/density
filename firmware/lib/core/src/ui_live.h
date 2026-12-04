// Display 1's view of the names the host (Live) sends (LabelStore, LIVE_SYSEX.md). Not in the
// page list: Ui::secondaryView picks it when the current bank has any name; with none, the
// second view is exactly what it was without Live.
//
// Idle: the bank's title on an inverted top line, then one line per group (row of knobs, one
// device or track each), groups 1-4 top to bottom, in large text when the name fits (10
// characters on a 128-pixel display), otherwise small.
//
// While an analog control moves, and for kHoldMs after it stops (it counts as moving for the
// filter's settle time, 300 ms by default, before that): its group's name (or the bank title)
// small with its value 0-127 on the right, its name large (its label, or "Knob 7" if it has
// none), the value as the host shows it large ("-12.0 dB"; or the 0-127 value if none has
// arrived), and a bar of its stored value along the bottom (hollow with a tick at the
// physical position while it waits to be picked up).
#pragma once
#include "ui_page.h"
#include "labels.h"
#include "density/engine_view.h"

namespace density {

class LiveView : public Page {
public:
    static constexpr uint32_t kHoldMs = 1500;

    LiveView(Hal& h, EngineView& e) : hal_(h), e_(e) {}
    void setLabels(const LabelStore* s) { s_ = s; }

    // True when this view has something to show for the current bank.
    bool active() const { return s_ && s_->hasNames(e_.bank()); }
    // The control on show, kNone while showing the names.
    AnalogId shown() const { return cur_; }

    const char* title() const override { return "Live"; }
    void tick(uint32_t nowMs) override;
    uint32_t contentKey() const override;
    void draw(Display& d, int16_t height) const override;

private:
    uint8_t count() const;
    void drawNames(Display& d, int16_t height) const;
    void drawControl(Display& d, int16_t height) const;
    const char* bankTitle(BankId b) const;

    Hal& hal_;
    EngineView& e_;
    const LabelStore* s_ = nullptr;
    AnalogId cur_ = kNone;
    BankId bank_ = kNone;
    uint32_t until_ = 0;
};

}  // namespace density
