// The screen-and-encoder user interface.
//
//   Ui ui(hal, engine);
//   ui.loadCalibration();          // once at start-up, after the engine has its config
//   ui.setMessage(err.c_str());    // e.g. when the config failed to load
//   loop: ui.update(hal.millis()); // once per main-loop pass
//
// Encoder 0 drives it (see ui_page.h for the interaction). Display 0 shows the current page
// with a hint line at the bottom; display 1 shows a second view chosen by secondaryView():
// the names from Live (ui_live.h) when the current bank has any, otherwise as before.
//
// Cost per update(): reads the encoder, ticks the pages, hashes what each display would show,
// and redraws + flushes at most ONE display, only if its content changed and it was last
// flushed at least kMinRedrawMs ago. No heap allocation in steady state.
#pragma once
#include "density/engine_view.h"
#include "density/hal.h"
#include "ui_page.h"
#include "ui_pages.h"
#include "ui_live.h"

namespace density {

class Ui {
public:
    static constexpr uint32_t kLongPressMs = 600;
    static constexpr uint32_t kMinRedrawMs = 40;   // at most 25 redraws a second per display
    static constexpr uint8_t kUiDisplays = 2;      // displays the UI draws on (0: page, 1: second view)

    Ui(Hal& hal, EngineView& engine);

    void update(uint32_t nowMs);

    // A line for the About page (e.g. why the config did not load). Showing a non-empty
    // message also switches display 0 to the About page, unless a page is being adjusted.
    void setMessage(const char* msg);

    // Reads /cal.json and applies the pedal calibrations it holds. False if there is no file
    // or it is not readable.
    bool loadCalibration() { return cal_.load(); }

    // The device settings the Settings page shows and changes (settings.h). Null (the
    // default) = none: the page says so and cannot be opened.
    void setSettings(Settings* s) { settings_.setSettings(s); }

    // Names sent by the host (LiveLink). Null (the default) = none: display 1 never shows them.
    void setLabels(const LabelStore* s) { live_.setLabels(s); }

    // True: the names from Live are drawn on display 0 instead of display 1 (config
    // "live_display": 1), for a board with one working screen. They give way to the pages
    // while the encoder is in use and for kMenuHoldMs after, and whenever a page is open.
    void setLiveOnFirst(bool on) { liveOnFirst_ = on; }
    static constexpr uint32_t kMenuHoldMs = 4000;

    // For tests and integration code.
    uint8_t pageCount() const { return kNumPages; }
    uint8_t pageIndex() const { return cur_; }
    const Page& page() const { return *pages_[cur_]; }
    bool editing() const { return editing_; }
    const CalibrationPage& calibrationPage() const { return cal_; }
    const LevelsPage& levelsPage() const { return levels_; }
    const AboutPage& aboutPage() const { return about_; }
    const SettingsPage& settingsPage() const { return settings_; }
    const LiveView& liveView() const { return live_; }

    // Page indices, in browsing order.
    enum : uint8_t { kBanks = 0, kLevels, kCalibration, kSettings, kAbout, kNumPages };

private:
    // The one place that decides what display 1 shows.
    Page& secondaryView();
    // True when display 0 shows the names from Live rather than the current page.
    bool liveOnPrimary(uint32_t nowMs) const;

    void handleInput(uint32_t nowMs);
    void turn(int steps);
    void press();
    void longPress();
    void leavePage();
    void drawHint(Display& d) const;
    uint32_t hintKey() const;
    void render(uint8_t i);

    Hal& hal_;

    BanksPage banks_;
    LevelsPage levels_;
    CalibrationPage cal_;
    SettingsPage settings_;
    AboutPage about_;
    BankNameView bankName_;
    LiveView live_;
    Page* pages_[kNumPages];

    uint8_t cur_ = kBanks;
    bool editing_ = false;
    bool liveOnFirst_ = false;
    bool menuUsed_ = false;      // the encoder has been touched since start-up
    uint32_t menuAt_ = 0;        // when it was last touched
    bool primaryLive_ = false;   // what display 0 shows this pass

    // Encoder switch.
    bool down_ = false, longFired_ = false;
    uint32_t downAt_ = 0;

    // Per display: what was last drawn, and when it was last flushed.
    uint32_t key_[kMaxDisplays] = {};
    bool dirty_[kMaxDisplays] = {true, true};
    bool everFlushed_[kMaxDisplays] = {};
    uint32_t lastFlush_[kMaxDisplays] = {};
    Page* shown_[kMaxDisplays] = {};
    uint8_t nextDisplay_ = 0;
};

}  // namespace density
