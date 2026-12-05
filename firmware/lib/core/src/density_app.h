// The whole application, portable: loads the configuration, then runs the engine,
// the LEDs and the UI once per loop pass. The board glue (src/app.cpp) only forwards to this,
// so the same code runs in native tests against FakeHal.
#pragma once
#include "density/hal.h"
#include "density/model.h"
#include "boot_animation.h"
#include "engine.h"
#include "led_engine.h"
#include "live_link.h"
#include "settings.h"
#include "ui.h"
#include <memory>
#include <string>

namespace density {

class App {
public:
    explicit App(Hal& hal) : hal_(hal) {}

    // Reads /config.json (built-in defaults if it is missing or invalid; the reason is
    // logged and shown on the About page), then /cal.json, then /settings.json (device
    // settings that override config.json's values: settings.h).
    void setup();
    // One loop pass: poll hardware, run engine, take names from Live (LiveLink), LEDs, UI. Until the start-up rainbow
    // (boot_animation.h; config "boot_animation") has run, it drives the LEDs instead of
    // LedEngine; the engine and UI run as usual underneath.
    void loop();

    // True until the start-up rainbow is over (false at once when it is switched off).
    bool bootAnimationActive() const { return bootAnim_ && !bootAnim_->done(); }

    Engine& engine() { return *engine_; }
    Ui& ui() { return *ui_; }
    LiveLink& live() { return *live_; }
    Settings& settings() { return *settings_; }
    // The Config in force: config.json's, with any device settings applied.
    const Config& config() const { return cfg_; }
    const std::string& message() const { return message_; }

    static constexpr const char* kConfigPath = "/config.json";

private:
    Hal& hal_;
    Config cfg_;
    std::string message_;
    std::unique_ptr<Engine> engine_;
    std::unique_ptr<LedEngine> leds_;
    std::unique_ptr<BootAnimation> bootAnim_;
    std::unique_ptr<Ui> ui_;
    std::unique_ptr<LiveLink> live_;
    std::unique_ptr<Settings> settings_;
};

}  // namespace density
