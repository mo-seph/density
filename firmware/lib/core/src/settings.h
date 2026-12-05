// Device settings: a few config values that can also be changed on the device, on the
// Settings page (ui_pages.h), and are kept in /settings.json on the board's flash.
//
//   Settings s(hal, cfg, engine);   // after the engine exists; cfg is the live Config
//   s.load();                       // once at start-up, after config.json (and /cal.json)
//   s.set(i, value);                // from the page: applies it at once and saves
//
// Precedence: config.json gives every setting its default. A value changed on the device
// is an override: it goes into /settings.json, wins over config.json and survives a new
// config upload. Only overrides are written, so a setting never changed on the device keeps
// following config.json. Setting a value back to what config.json says removes its override.
// resetToConfig() removes them all and deletes the file.
//
// The file is a flat JSON object whose keys are the config.json key names:
//     {"pickup_enabled":false}
// Unknown keys are ignored (a newer firmware's settings do not upset an older one), as is a
// known key with a value of the wrong type or out of range. A file that is not a JSON object
// is ignored as a whole and reported in the log.
//
// To add a setting: one entry in kSettingTable (settings.cpp) and its apply function. The
// page lists the table in order, so nothing in the UI changes.
#pragma once
#include "density/engine_view.h"
#include "density/hal.h"
#include "density/model.h"
#include <cstddef>
#include <cstdint>
#include <string>

namespace density {

constexpr const char* kSettingsPath = "/settings.json";

enum class SettingKind : uint8_t {
    Bool,     // on / off; a press on the page toggles it
    Choice,   // whole number minValue..maxValue: press to edit, turn to change, press to set
    Action,   // not a value: press, then press again to confirm, runs `run`
};

class Settings;

struct SettingDef {
    const char* id;                // key in config.json and in /settings.json
    const char* label;             // on the page, at most kMaxLabel characters
    SettingKind kind;
    int16_t minValue, maxValue;    // Choice: the range (Bool: 0 and 1)
    const char* const* names;      // Choice: a name per value from minValue, or null for numbers
    // The value config.json gives (Bool: 0 / 1). Not used for an Action.
    int16_t (*fromConfig)(const Config& cfg);
    // Make `value` take effect now: update the live Config and tell whoever needs to know.
    void (*apply)(Config& cfg, EngineView& engine, int16_t value);
    // Action only.
    void (*run)(Settings& s);
};

class Settings {
public:
    static constexpr uint8_t kMaxSettings = 16;
    static constexpr size_t kMaxLabel = 12;

    enum class LoadResult : uint8_t { NoFile, Loaded, Unreadable };

    // The built-in table. `cfg` is the Config the firmware runs on (App's): its values at
    // construction are taken as config.json's; apply functions change it afterwards.
    Settings(Hal& hal, Config& cfg, EngineView& engine);
    // Another table (tests). At most kMaxSettings entries are used.
    Settings(Hal& hal, Config& cfg, EngineView& engine, const SettingDef* table, uint8_t count);

    // Read /settings.json and apply the overrides it holds. Unreadable: logged, ignored.
    LoadResult load();

    uint8_t count() const { return n_; }
    const SettingDef& def(uint8_t i) const { return table_[i < n_ ? i : 0]; }
    int16_t value(uint8_t i) const { return i < n_ ? value_[i] : 0; }
    int16_t configValue(uint8_t i) const { return i < n_ ? config_[i] : 0; }
    // The device, not config.json, decides this one (it is in /settings.json).
    bool overridden(uint8_t i) const { return i < n_ && over_[i]; }
    bool anyOverridden() const;
    int find(const char* id) const;   // index, or -1

    // A value chosen on the device: clamped to the setting's range, applied and saved.
    // Nothing is applied or written if it is the value already in force. False if the file
    // could not be written (the value is in force regardless).
    bool set(uint8_t i, int16_t v);
    // Run an Action entry.
    void run(uint8_t i);
    // Every setting back to config.json's value; /settings.json removed. False if the file
    // could not be removed or emptied.
    bool resetToConfig();

    // "on" / "off", the Choice's name, or the number.
    void valueText(uint8_t i, int16_t v, char* out, size_t cap) const;
    // Changes whenever a value or override changes (for the page's content key).
    uint32_t version() const { return version_; }
    // The file text for the current overrides: {"id":value,...}
    std::string format() const;

private:
    void init(const SettingDef* table, uint8_t count);
    bool save();

    Hal& hal_;
    Config& cfg_;
    EngineView& engine_;
    const SettingDef* table_;
    uint8_t n_ = 0;
    int16_t value_[kMaxSettings] = {};
    int16_t config_[kMaxSettings] = {};
    bool over_[kMaxSettings] = {};
    bool fileExists_ = false;
    uint32_t version_ = 0;
};

}  // namespace density
