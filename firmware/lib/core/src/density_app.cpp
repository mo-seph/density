#include "density_app.h"
#include "config_loader.h"

namespace density {

void App::setup() {
    const HardwareInfo& hw = hal_.info();
    std::string json;
    std::string logLine;
    if (!hal_.readFile(kConfigPath, json)) {
        defaultConfig(hw, cfg_);
        message_ = "No config.json: using defaults";
        logLine = message_;
    } else {
        std::string err;
        if (!loadConfig(json, hw, cfg_, err)) {
            message_ = err;   // the screen has little room: no prefix there
            logLine = "config.json: " + err;
        } else {
            for (const std::string& w : configWarnings(cfg_, hw)) {
                hal_.log(("config warning: " + w).c_str());
            }
        }
    }
    json.clear();
    json.shrink_to_fit();

    engine_.reset(new Engine(hal_, cfg_));
    leds_.reset(new LedEngine(hal_, *engine_));
    bootAnim_.reset(new BootAnimation(hal_, hw.litPads(), cfg_.ledBrightness, cfg_.bootAnimation));
    ui_.reset(new Ui(hal_, *engine_));
    ui_->loadCalibration();
    // Device settings last: they override config.json's values (settings.h).
    settings_.reset(new Settings(hal_, cfg_, *engine_));
    settings_->load();
    ui_->setSettings(settings_.get());
    live_.reset(new LiveLink(hal_, cfg_.liveLabels, cfg_.numBanks));
    if (cfg_.liveLabels) ui_->setLabels(&live_->labels());
    ui_->setLiveOnFirst(cfg_.liveDisplay == 0);

    if (!message_.empty()) {
        hal_.log(logLine.c_str());
        ui_->setMessage(message_.c_str());
    } else {
        hal_.log(("config loaded: " + cfg_.name).c_str());
    }
}

void App::loop() {
    hal_.poll();
    engine_->update();
    const uint32_t now = hal_.millis();
    if (bootAnim_ && !bootAnim_->done()) {
        if (!bootAnim_->update(now, engine_->booted())) leds_->invalidate();   // hand over: full frame
    }
    live_->update(now);
    if (!bootAnim_ || bootAnim_->done()) leds_->update(now);
    ui_->update(now);
}

}  // namespace density
