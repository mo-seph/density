#include "settings.h"
#include <ArduinoJson.h>
#include <cstdio>
#include <cstring>

namespace density {

namespace {

// ---------------------------------------------------------------- the settings
// One entry per setting, in the order the page lists them. See settings.h to add one.

int16_t pickupFromConfig(const Config& c) { return c.pickupEnabled ? 1 : 0; }
void applyPickup(Config& c, EngineView& e, int16_t v) {
    c.pickupEnabled = v != 0;
    e.setPickupEnabled(v != 0);
}

int16_t indicatorFromConfig(const Config& c) { return c.pickupIndicator ? 1 : 0; }
void applyIndicator(Config& c, EngineView&, int16_t v) { c.pickupIndicator = v != 0; }   // LedEngine reads it live

void runReset(Settings& s) { s.resetToConfig(); }

const SettingDef kSettingTable[] = {
    {"pickup_enabled", "Pickup", SettingKind::Bool, 0, 1, nullptr, pickupFromConfig, applyPickup, nullptr},
    {"pickup_indicator", "Pickup light", SettingKind::Bool, 0, 1, nullptr, indicatorFromConfig, applyIndicator, nullptr},
    {"reset", "Reset to config", SettingKind::Action, 0, 0, nullptr, nullptr, nullptr, runReset},
};

constexpr uint8_t kSettingCount = sizeof kSettingTable / sizeof kSettingTable[0];

}  // namespace

// ---------------------------------------------------------------- Settings

Settings::Settings(Hal& hal, Config& cfg, EngineView& engine)
    : hal_(hal), cfg_(cfg), engine_(engine), table_(kSettingTable) {
    init(kSettingTable, kSettingCount);
}

Settings::Settings(Hal& hal, Config& cfg, EngineView& engine, const SettingDef* table, uint8_t count)
    : hal_(hal), cfg_(cfg), engine_(engine), table_(table) {
    init(table, count);
}

void Settings::init(const SettingDef* table, uint8_t count) {
    table_ = table;
    n_ = count < kMaxSettings ? count : kMaxSettings;
    for (uint8_t i = 0; i < n_; ++i) {
        const SettingDef& d = table_[i];
        config_[i] = (d.kind != SettingKind::Action && d.fromConfig) ? d.fromConfig(cfg_) : 0;
        value_[i] = config_[i];
        over_[i] = false;
    }
}

int Settings::find(const char* id) const {
    for (uint8_t i = 0; i < n_; ++i)
        if (id && std::strcmp(table_[i].id, id) == 0) return i;
    return -1;
}

bool Settings::anyOverridden() const {
    for (uint8_t i = 0; i < n_; ++i)
        if (over_[i]) return true;
    return false;
}

Settings::LoadResult Settings::load() {
    std::string text;
    if (!hal_.readFile(kSettingsPath, text)) return LoadResult::NoFile;
    fileExists_ = true;
    unsigned applied = 0;
    {
        JsonDocument doc;   // heap, start-up only; freed at the end of this block
        DeserializationError de = deserializeJson(doc, text);
        if (de || !doc.is<JsonObjectConst>()) {
            char msg[96];
            snprintf(msg, sizeof msg, "settings.json: not readable (%s), ignored: config.json decides",
                     de ? de.c_str() : "not a JSON object");
            hal_.log(msg);
            return LoadResult::Unreadable;
        }
        JsonObjectConst root = doc.as<JsonObjectConst>();
        for (uint8_t i = 0; i < n_; ++i) {
            const SettingDef& d = table_[i];
            if (d.kind == SettingKind::Action) continue;
            JsonVariantConst v = root[d.id];
            if (v.isNull()) continue;
            bool good = false;
            int16_t x = 0;
            if (d.kind == SettingKind::Bool && v.is<bool>()) {
                x = v.as<bool>() ? 1 : 0;
                good = true;
            } else if (d.kind == SettingKind::Choice && v.is<long>()) {
                long l = v.as<long>();
                good = l >= d.minValue && l <= d.maxValue;
                x = static_cast<int16_t>(l);
            }
            if (!good) {
                char msg[96];
                snprintf(msg, sizeof msg, "settings.json: '%s' ignored (not a value it can take)", d.id);
                hal_.log(msg);
                continue;
            }
            value_[i] = x;
            over_[i] = true;
            ++applied;
        }
    }
    for (uint8_t i = 0; i < n_; ++i)
        if (over_[i] && table_[i].apply) table_[i].apply(cfg_, engine_, value_[i]);
    ++version_;
    char msg[64];
    snprintf(msg, sizeof msg, "settings.json: %u setting(s) set on the device", applied);
    hal_.log(msg);
    return LoadResult::Loaded;
}

bool Settings::set(uint8_t i, int16_t v) {
    if (i >= n_) return true;
    const SettingDef& d = table_[i];
    if (d.kind == SettingKind::Action) return true;
    if (v < d.minValue) v = d.minValue;
    if (v > d.maxValue) v = d.maxValue;
    if (v == value_[i]) return true;   // nothing changed: nothing applied, nothing written
    value_[i] = v;
    over_[i] = v != config_[i];
    if (d.apply) d.apply(cfg_, engine_, v);
    ++version_;
    return save();
}

void Settings::run(uint8_t i) {
    if (i < n_ && table_[i].kind == SettingKind::Action && table_[i].run) table_[i].run(*this);
}

bool Settings::resetToConfig() {
    for (uint8_t i = 0; i < n_; ++i) {
        const SettingDef& d = table_[i];
        if (d.kind == SettingKind::Action) continue;
        if (value_[i] != config_[i] && d.apply) d.apply(cfg_, engine_, config_[i]);
        value_[i] = config_[i];
        over_[i] = false;
    }
    ++version_;
    return save();
}

// Overrides present: write them. None: remove the file if there is one (or, on a board that
// cannot delete files, leave an empty object, which means the same).
bool Settings::save() {
    if (anyOverridden()) {
        if (!hal_.writeFile(kSettingsPath, format())) return false;
        fileExists_ = true;
        return true;
    }
    if (!fileExists_) return true;
    if (hal_.removeFile(kSettingsPath) || hal_.writeFile(kSettingsPath, "{}\n")) {
        fileExists_ = false;
        return true;
    }
    return false;
}

std::string Settings::format() const {
    std::string s = "{";
    char buf[16];
    bool first = true;
    for (uint8_t i = 0; i < n_; ++i) {
        if (!over_[i]) continue;
        const SettingDef& d = table_[i];
        if (!first) s += ',';
        first = false;
        s += '"';
        s += d.id;
        s += "\":";
        if (d.kind == SettingKind::Bool) {
            s += value_[i] ? "true" : "false";
        } else {
            snprintf(buf, sizeof buf, "%d", value_[i]);
            s += buf;
        }
    }
    s += "}\n";
    return s;
}

void Settings::valueText(uint8_t i, int16_t v, char* out, size_t cap) const {
    if (!cap) return;
    out[0] = 0;
    if (i >= n_) return;
    const SettingDef& d = table_[i];
    switch (d.kind) {
        case SettingKind::Bool: snprintf(out, cap, "%s", v ? "on" : "off"); break;
        case SettingKind::Choice:
            if (d.names && v >= d.minValue && v <= d.maxValue) snprintf(out, cap, "%s", d.names[v - d.minValue]);
            else snprintf(out, cap, "%d", v);
            break;
        case SettingKind::Action: break;
    }
}

}  // namespace density
