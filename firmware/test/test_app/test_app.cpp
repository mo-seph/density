// End-to-end: the real config file, loader, engine, LED engine and UI together on FakeHal.
#include <unity.h>
#include <fstream>
#include <sstream>
#include "../../lib/core/src/density_app.h"
#include "boards/boards.h"
#include "fake_hal.h"
#include <memory>

using namespace density;

static std::string readExample() {
    // The prototype's example config lives with the board, in hardware/density-proto/board/.
    // PlatformIO runs tests from firmware/; the other paths cover running from elsewhere.
    std::string here = __FILE__;
    std::string dir = here.substr(0, here.find_last_of('/') + 1);
    for (const std::string& p : {std::string("../hardware/density-proto/board/config.json"),
                                 dir + "../../../hardware/density-proto/board/config.json"}) {
        std::ifstream f(p);
        if (f) { std::stringstream ss; ss << f.rdbuf(); return ss.str(); }
    }
    return "";
}

static void run(FakeHal& hal, App& app, int ms) {
    for (int i = 0; i < ms; ++i) { hal.advance(1); app.loop(); }
}

// Move a control smoothly to a raw value, the way a hand would.
static void sweep(FakeHal& hal, App& app, AnalogId a, int to, int stepsMs = 200) {
    int from = hal.raw[a];
    for (int i = 1; i <= stepsMs; ++i) {
        hal.setAnalog(a, uint16_t(from + (to - from) * i / stepsMs));
        hal.advance(1);
        app.loop();
    }
    run(hal, app, 50);
}

static const MidiMsg* lastSent(FakeHal& hal, MidiType t, uint8_t number) {
    for (auto it = hal.sent.rbegin(); it != hal.sent.rend(); ++it)
        if (it->type == t && it->number == number) return &*it;
    return nullptr;
}

void setUp() {}
void tearDown() {}

static void test_missing_config_uses_defaults_and_says_so() {
    FakeHal hal;
    App app(hal);
    app.setup();
    TEST_ASSERT_FALSE(app.message().empty());
    run(hal, app, 200);
    TEST_ASSERT_EQUAL(0, (int)hal.sent.size());
    sweep(hal, app, 0, 4055);
    const MidiMsg* m = lastSent(hal, MidiType::CC, 16);
    TEST_ASSERT_NOT_NULL(m);
    TEST_ASSERT_EQUAL(127, m->value);
}

// Every string drawn on a display, joined with spaces (wrapped lines read as one text).
static std::string joined(FakeDisplay& d) {
    std::string out;
    for (const auto& t : d.textItems) { if (!out.empty()) out += ' '; out += t.s; }
    return out;
}

static void test_bad_config_reports_error() {
    FakeHal hal;
    hal.files["/config.json"] = "{ \"banks\": [ { \"name\": 3 ";
    App app(hal);
    app.setup();
    // The screen message is the loader's text without a "config.json: " prefix ...
    TEST_ASSERT_TRUE_MESSAGE(app.message().find("not valid JSON") != std::string::npos, app.message().c_str());
    TEST_ASSERT_TRUE_MESSAGE(app.message().find("never closed") != std::string::npos, app.message().c_str());
    TEST_ASSERT_TRUE(app.message().rfind("config.json", 0) != 0);
    // ... the log line keeps it.
    bool logged = false;
    for (auto& l : hal.logs) logged = logged || l == "config.json: " + app.message();
    TEST_ASSERT_TRUE(logged);
    run(hal, app, 100);
    TEST_ASSERT_EQUAL(Ui::kAbout, app.ui().pageIndex());
    TEST_ASSERT_TRUE_MESSAGE(joined(hal.fakeDisplay(0)).find(app.message()) != std::string::npos,
                             hal.fakeDisplay(0).allText().c_str());
}

static void test_config_range_error_detail_visible() {
    FakeHal hal;
    hal.files["/config.json"] = R"({"banks":[{},{},{},{}],
        "groups":[{"name":"knob buttons","pads":"pad1-16","action":"toggle","send":{"type":"note","first":100,"bank_offset":16}}]})";
    App app(hal);
    app.setup();
    run(hal, app, 200);
    TEST_ASSERT_TRUE_MESSAGE(joined(hal.fakeDisplay(0)).find("pad16 in bank 4 would be 163") != std::string::npos,
                             hal.fakeDisplay(0).allText().c_str());
}

static void encPress(FakeHal& hal, App& app) {
    hal.setEncoderPressed(0, true);  run(hal, app, 20);
    hal.setEncoderPressed(0, false); run(hal, app, 20);
}
// A move without the trailing pause of sweep().
static void glide(FakeHal& hal, App& app, AnalogId a, int to, int ms) {
    int from = hal.raw[a];
    for (int i = 1; i <= ms; ++i) {
        hal.setAnalog(a, uint16_t(from + (to - from) * i / ms));
        hal.advance(1);
        app.loop();
    }
}
static int count(FakeHal& hal, MidiType t, uint8_t number) {
    int n = 0;
    for (auto& m : hal.sent) n += (m.type == t && m.number == number);
    return n;
}

static void test_pedal_calibration_ignores_spike() {
    FakeHal hal;
    hal.files["/config.json"] = "{}";
    hal.setAllAnalog(2000);
    hal.setAnalog(17, 500);
    App app(hal);
    app.setup();
    run(hal, app, 50);
    hal.turn(0, 2); run(hal, app, 20);   // -> Pedal cal page
    TEST_ASSERT_EQUAL(Ui::kCalibration, app.ui().pageIndex());
    encPress(hal, app);                  // enter page
    encPress(hal, app);                  // start pedal 1
    TEST_ASSERT_TRUE(app.ui().calibrationPage().running());
    glide(hal, app, 17, 3500, 300);
    hal.setAnalog(17, 4095); run(hal, app, 1);   // one-sample glitch
    hal.setAnalog(17, 3500); run(hal, app, 50);
    glide(hal, app, 17, 500, 300);
    encPress(hal, app);                  // save
    AnalogCal c = app.engine().calibration(17);
    TEST_ASSERT_TRUE(c.rawMax < 3500);
    hal.clearSent();
    sweep(hal, app, 17, 3500, 300);
    run(hal, app, 400);
    const MidiMsg* m = lastSent(hal, MidiType::CC, 33);   // default: pedal 1 = CC 33
    TEST_ASSERT_NOT_NULL(m);
    TEST_ASSERT_EQUAL_MESSAGE(127, m->value, "pedal at its real full travel does not reach 127");
}

static void test_pedal_calibration_cancel_sends_nothing() {
    FakeHal hal;
    hal.files["/config.json"] = "{}";   // pedals in jump mode
    hal.setAllAnalog(2000);
    App app(hal);
    app.setup();
    run(hal, app, 50);
    hal.turn(0, 2); run(hal, app, 20);
    encPress(hal, app);
    encPress(hal, app);
    TEST_ASSERT_TRUE(app.ui().calibrationPage().running());
    glide(hal, app, 17, 3500, 200);
    // Hold the encoder while still moving the pedal: the long press (cancel) fires 50 ms
    // after the pedal stops, inside the filter's settle time.
    hal.setEncoderPressed(0, true);
    glide(hal, app, 17, 3000, int(Ui::kLongPressMs) - 50);
    TEST_ASSERT_TRUE(app.ui().calibrationPage().running());
    TEST_ASSERT_TRUE(app.engine().analog(17).moving);
    run(hal, app, 100);
    TEST_ASSERT_FALSE(app.ui().calibrationPage().running());
    TEST_ASSERT_TRUE(app.engine().analog(17).moving);
    hal.setEncoderPressed(0, false);
    run(hal, app, 1000);
    TEST_ASSERT_EQUAL(0, (int)hal.sent.size());
}

static void test_cal_file_before_boot_sends_nothing() {
    FakeHal hal;
    hal.files["/config.json"] = R"({"groups":[{"controls":"pedal1-2","pickup":"pickup"}]})";
    hal.files["/cal.json"] = "{\"pedals\":[[500,3000],[600,3500]]}";
    hal.setAllAnalog(2000);
    App app(hal);
    app.setup();
    run(hal, app, 1000);
    TEST_ASSERT_EQUAL(0, (int)hal.sent.size());
    TEST_ASSERT_TRUE(app.engine().analog(17).pickedUp);
    TEST_ASSERT_TRUE(app.engine().analog(18).pickedUp);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, 1500 / 2500.0f, app.engine().analog(17).stored);
}

static void test_bank_select_pad_with_send_tells_host() {
    FakeHal hal;
    hal.files["/config.json"] = R"({"banks":[{"name":"A"},{"name":"B"}],
        "groups":[{"pads":"pad17-18","action":"bank_select","send":{"type":"cc","first":100}}]})";
    hal.setAllAnalog(2000);
    App app(hal);
    app.setup();
    TEST_ASSERT_EQUAL_STRING("", app.message().c_str());
    run(hal, app, 50);
    hal.setPad(17, true);  run(hal, app, 20);
    hal.setPad(17, false); run(hal, app, 20);
    TEST_ASSERT_EQUAL(1, app.engine().bank());
    TEST_ASSERT_EQUAL(1, count(hal, MidiType::CC, 101));
    TEST_ASSERT_EQUAL(127, lastSent(hal, MidiType::CC, 101)->value);
    TEST_ASSERT_EQUAL(1, (int)hal.sent.size());
}

static void test_bank_change_while_knob_moving_waits_for_pickup() {
    FakeHal hal;
    hal.files["/config.json"] = R"({"banks":[{},{}],"groups":[
        {"controls":"knob1","pickup":"pickup","send":{"type":"cc","first":16,"bank_offset":16}},
        {"pads":"pad17-18","action":"bank_select"}]})";
    hal.setAllAnalog(2000);
    App app(hal);
    app.setup();
    TEST_ASSERT_EQUAL_STRING("", app.message().c_str());
    run(hal, app, 50);
    // Bank 2's stored value for knob 1 is its boot value, ~0.49. Knob to the bottom in bank 1,
    glide(hal, app, 0, 100, 200);
    // then up, switching bank half way.
    glide(hal, app, 0, 800, 100);
    hal.setPad(17, true);
    glide(hal, app, 0, 1500, 100);
    hal.setPad(17, false);
    TEST_ASSERT_EQUAL(1, app.engine().bank());
    TEST_ASSERT_EQUAL_MESSAGE(0, count(hal, MidiType::CC, 32), "sent on bank 2 before pickup");
    glide(hal, app, 0, 2600, 100);
    TEST_ASSERT_TRUE(count(hal, MidiType::CC, 32) > 0);
    const MidiMsg* first = nullptr;
    for (auto& m : hal.sent) if (m.number == 32) { first = &m; break; }
    TEST_ASSERT_INT_WITHIN(5, 63, first->value);
}

// A knob whose value Live sets to 0 while it sits half way, with the pad lit by MIDI
// (the Sends bank with a send switched off): with the indicator off the pad is plain
// dark, and the knob still waits for pickup; with it on, the pad blinks red.
static void pickupIndicatorRun(bool indicator) {
    FakeHal hal;
    std::string json = R"({"boot_animation": false, "pickup_indicator": )";
    json += indicator ? "true" : "false";
    json += R"(, "groups":[
        {"controls":"knob1","pickup":"pickup","send":{"type":"cc","first":16}},
        {"pads":"pad1","action":"momentary","send":{"type":"note","first":36},"led":{"mode":"midi","hue":"bank"}}]})";
    hal.files["/config.json"] = json;
    hal.setAllAnalog(2000);
    App app(hal);
    app.setup();
    TEST_ASSERT_EQUAL_STRING("", app.message().c_str());
    run(hal, app, 100);
    glide(hal, app, 0, 2100, 100);            // pick the knob up where it is
    run(hal, app, 500);                       // and let it settle (a moving knob ignores the host)
    hal.injectNote(1, 36, 0);
    hal.injectCC(1, 16, 0);                   // Live: the send is at 0
    run(hal, app, 20);
    TEST_ASSERT_FALSE(app.engine().analog(0).pickedUp);
    const size_t before = hal.sent.size();
    int lit = 0, dark = 0, red = 0;
    for (int i = 0; i < 40; ++i) {
        run(hal, app, 15);
        const Rgb c = hal.leds[0];
        if (c.r + c.g + c.b == 0) ++dark; else ++lit;
        if (c.r > 0 && c.g == 0 && c.b == 0) ++red;
    }
    if (indicator) {
        TEST_ASSERT_TRUE_MESSAGE(lit > 5 && dark > 5, "indicator on: blinks");
        TEST_ASSERT_EQUAL_MESSAGE(lit, red, "indicator on: red, turn down");
    } else {
        TEST_ASSERT_EQUAL_MESSAGE(40, dark, "indicator off: plain dark");
    }
    glide(hal, app, 0, 1500, 100);            // moved, but not to the bottom: still waiting
    TEST_ASSERT_EQUAL_MESSAGE(before, hal.sent.size(), "sent before pickup");
    TEST_ASSERT_FALSE(app.engine().analog(0).pickedUp);
    glide(hal, app, 0, 40, 200);              // at the bottom: picked up
    TEST_ASSERT_TRUE(app.engine().analog(0).pickedUp);
}

static void test_pickup_indicator_on_blinks() { pickupIndicatorRun(true); }
static void test_pickup_indicator_off_keeps_pickup_without_blinking() { pickupIndicatorRun(false); }

// ---------------------------------------------------------------- device settings

// Knob 1 waits for pickup (its group says so), pad 1 under it lit static.
static std::string settingsConfig(const char* top = "") {
    std::string json = std::string(R"({"boot_animation": false, )") + top + R"( "groups":[
        {"controls":"knob1","pickup":"pickup","send":{"type":"cc","first":16}},
        {"pads":"pad1","action":"momentary","send":{"type":"note","first":36},"led":{"mode":"static","hue":120}}]})";
    return json;
}
static void longHold(FakeHal& hal, App& app) {
    hal.setEncoderPressed(0, true);  run(hal, app, Ui::kLongPressMs + 50);
    hal.setEncoderPressed(0, false); run(hal, app, 20);
}
static void turnEnc(FakeHal& hal, App& app, int steps) { hal.turn(0, int8_t(steps)); run(hal, app, 5); }
// From browsing: go to the Settings page and open it.
static void openSettings(FakeHal& hal, App& app) {
    while (app.ui().pageIndex() != Ui::kSettings) turnEnc(hal, app, 1);
    encPress(hal, app);
    TEST_ASSERT_TRUE(app.ui().editing());
}
// Pick knob 1 up where it is, let it settle, then the host moves its value to 0.
static void hostMovesKnob1(FakeHal& hal, App& app) {
    glide(hal, app, 0, hal.raw[0] + 100, 100);
    run(hal, app, 500);
    hal.injectCC(1, 16, 0);
    run(hal, app, 20);
}
static int blinkCount(FakeHal& hal, App& app, int* litOut = nullptr) {
    int lit = 0, dark = 0;
    for (int i = 0; i < 40; ++i) {
        run(hal, app, 15);
        const Rgb c = hal.leds[0];
        if (c.r + c.g + c.b == 0) ++dark; else ++lit;
    }
    if (litOut) *litOut = lit;
    return dark;
}

static void test_settings_pickup_off_sends_at_once() {
    FakeHal hal;
    hal.files["/config.json"] = settingsConfig();
    hal.setAllAnalog(2000);
    App app(hal);
    app.setup();
    TEST_ASSERT_EQUAL_STRING("", app.message().c_str());
    run(hal, app, 100);
    hostMovesKnob1(hal, app);
    TEST_ASSERT_FALSE(app.engine().analog(0).pickedUp);   // pickup on (config): waits
    size_t before = hal.sent.size();
    glide(hal, app, 0, 2300, 100);
    TEST_ASSERT_EQUAL_MESSAGE(before, hal.sent.size(), "pickup on: nothing sent");

    // Pickup off on the device: the waiting knob is released at once, without sending.
    openSettings(hal, app);
    before = hal.sent.size();
    encPress(hal, app);
    TEST_ASSERT_FALSE(app.engine().pickupEnabled());
    TEST_ASSERT_TRUE(app.engine().analog(0).pickedUp);
    TEST_ASSERT_EQUAL_MESSAGE(before, hal.sent.size(), "switching sends nothing");
    TEST_ASSERT_EQUAL_STRING("{\"pickup_enabled\":false}\n", hal.files["/settings.json"].c_str());
    // its next movement sends its own value
    glide(hal, app, 0, 2500, 100);
    const MidiMsg* m = lastSent(hal, MidiType::CC, 16);
    TEST_ASSERT_NOT_NULL(m);
    TEST_ASSERT_UINT8_WITHIN(2, app.engine().value7(0), m->value);
    TEST_ASSERT_TRUE(m->value > 70);
    // a host change no longer makes it wait
    run(hal, app, 500);
    hal.injectCC(1, 16, 0);
    run(hal, app, 20);
    TEST_ASSERT_TRUE(app.engine().analog(0).pickedUp);
    before = hal.sent.size();
    glide(hal, app, 0, 2700, 100);
    TEST_ASSERT_TRUE_MESSAGE(hal.sent.size() > before, "pickup off: sends straight after a host change");
    // The group's configured mode is untouched: switching back on, a knob away from its
    // stored value (the host moved it meanwhile) waits again.
    run(hal, app, 500);
    hal.injectCC(1, 16, 0);
    run(hal, app, 20);
    TEST_ASSERT_TRUE(app.engine().analog(0).pickedUp);
    encPress(hal, app);   // Pickup on again
    TEST_ASSERT_TRUE(app.engine().pickupEnabled());
    TEST_ASSERT_FALSE(app.engine().analog(0).pickedUp);
    TEST_ASSERT_EQUAL(int(PickupMode::Pickup), int(app.config().analog[0][0].pickup));
    TEST_ASSERT_EQUAL(0, (int)hal.files.count("/settings.json"));   // back to config: no file
}

static void test_settings_pickup_light_off_stops_blink() {
    FakeHal hal;
    hal.files["/config.json"] = settingsConfig();
    hal.setAllAnalog(2000);
    App app(hal);
    app.setup();
    run(hal, app, 100);
    hostMovesKnob1(hal, app);
    TEST_ASSERT_FALSE(app.engine().analog(0).pickedUp);
    int lit = 0;
    int dark = blinkCount(hal, app, &lit);
    TEST_ASSERT_TRUE_MESSAGE(lit > 5 && dark > 5, "light on: blinks");
    openSettings(hal, app);
    turnEnc(hal, app, 1);
    encPress(hal, app);   // Pickup light off
    TEST_ASSERT_FALSE(app.config().pickupIndicator);
    dark = blinkCount(hal, app, &lit);
    TEST_ASSERT_EQUAL_MESSAGE(0, dark, "light off: the pad shows its static light");
    TEST_ASSERT_FALSE(app.engine().analog(0).pickedUp);   // pickup itself unchanged
    TEST_ASSERT_EQUAL_STRING("{\"pickup_indicator\":false}\n", hal.files["/settings.json"].c_str());
}

// config.json says one thing, /settings.json another: the device wins, and only for the
// settings in the file. A new config changes the others.
static void test_settings_precedence_over_config() {
    FakeHal hal;
    hal.files["/config.json"] = settingsConfig(R"("pickup_indicator": false, )");
    hal.files["/settings.json"] = "{\"pickup_indicator\":true}\n";
    {
        App app(hal);
        app.setup();
        Settings& st = app.settings();
        const int light = st.find("pickup_indicator"), pick = st.find("pickup_enabled");
        TEST_ASSERT_TRUE(light >= 0 && pick >= 0);
        TEST_ASSERT_TRUE(app.config().pickupIndicator);          // device: on
        TEST_ASSERT_TRUE(st.overridden(light));
        TEST_ASSERT_EQUAL(0, st.configValue(light));             // config: off
        TEST_ASSERT_TRUE(app.engine().pickupEnabled());          // untouched: config's default
        TEST_ASSERT_FALSE(st.overridden(pick));
        openSettings(hal, app);
        run(hal, app, 100);
        TEST_ASSERT_TRUE_MESSAGE(hal.fakeDisplay(0).shows("Pickup light      *on"), hal.fakeDisplay(0).allText().c_str());
        TEST_ASSERT_TRUE(hal.fakeDisplay(0).shows("Pickup             on"));   // no '*'
    }
    // A new config upload: pickup now off in config.json. The override survives; the
    // untouched setting follows the new config.
    hal.files["/config.json"] = settingsConfig(R"("pickup_indicator": false, "pickup_enabled": false, )");
    {
        App app(hal);
        app.setup();
        TEST_ASSERT_TRUE(app.config().pickupIndicator);
        TEST_ASSERT_FALSE(app.engine().pickupEnabled());
        TEST_ASSERT_FALSE(app.settings().overridden(app.settings().find("pickup_enabled")));
        TEST_ASSERT_EQUAL_STRING("{\"pickup_indicator\":true}\n", hal.files["/settings.json"].c_str());
    }
}

static void test_settings_reset_to_config() {
    FakeHal hal;
    hal.files["/config.json"] = settingsConfig();
    hal.files["/settings.json"] = "{\"pickup_enabled\":false,\"pickup_indicator\":false}";
    App app(hal);
    app.setup();
    TEST_ASSERT_FALSE(app.engine().pickupEnabled());
    TEST_ASSERT_FALSE(app.config().pickupIndicator);
    openSettings(hal, app);
    turnEnc(hal, app, 2);
    encPress(hal, app);
    TEST_ASSERT_EQUAL(1, (int)hal.files.count("/settings.json"));   // one press: only asks
    longHold(hal, app);                                              // cancel
    TEST_ASSERT_TRUE(app.ui().editing());
    TEST_ASSERT_EQUAL(1, (int)hal.files.count("/settings.json"));
    encPress(hal, app);
    encPress(hal, app);                                              // asked and confirmed
    TEST_ASSERT_EQUAL(0, (int)hal.files.count("/settings.json"));
    TEST_ASSERT_TRUE(app.engine().pickupEnabled());
    TEST_ASSERT_TRUE(app.config().pickupIndicator);
    TEST_ASSERT_FALSE(app.settings().anyOverridden());
}

static void test_settings_file_unknown_and_corrupt() {
    {   // unknown keys (a newer firmware's) are ignored; known ones still apply
        FakeHal hal;
        hal.files["/config.json"] = settingsConfig();
        hal.files["/settings.json"] = R"({"future_mode":"wild","levels":[1,2],"pickup_enabled":false,"n":{"a":1}})";
        App app(hal);
        app.setup();
        TEST_ASSERT_FALSE(app.engine().pickupEnabled());
        TEST_ASSERT_TRUE(app.config().pickupIndicator);
        TEST_ASSERT_EQUAL_STRING("", app.message().c_str());
    }
    {   // a known key with a value it cannot take is skipped, and logged
        FakeHal hal;
        hal.files["/config.json"] = settingsConfig();
        hal.files["/settings.json"] = R"({"pickup_enabled":"no","pickup_indicator":false})";
        App app(hal);
        app.setup();
        TEST_ASSERT_TRUE(app.engine().pickupEnabled());
        TEST_ASSERT_FALSE(app.config().pickupIndicator);
        bool logged = false;
        for (auto& l : hal.logs) logged = logged || l.find("'pickup_enabled' ignored") != std::string::npos;
        TEST_ASSERT_TRUE(logged);
    }
    {   // a corrupt file: ignored as a whole, said in the log; config.json decides
        FakeHal hal;
        hal.files["/config.json"] = settingsConfig(R"("pickup_enabled": false, )");
        hal.files["/settings.json"] = "{\"pickup_enabled\":tr";
        App app(hal);
        app.setup();
        TEST_ASSERT_EQUAL(int(Settings::LoadResult::Unreadable), int(app.settings().load()));
        TEST_ASSERT_FALSE(app.engine().pickupEnabled());
        TEST_ASSERT_FALSE(app.settings().anyOverridden());
        bool logged = false;
        for (auto& l : hal.logs) logged = logged || l.rfind("settings.json: not readable", 0) == 0;
        TEST_ASSERT_TRUE(logged);
        TEST_ASSERT_EQUAL_STRING("", app.message().c_str());   // like a bad /cal.json: not on the screen
        // the next change on the device replaces it with a good one
        openSettings(hal, app);
        encPress(hal, app);
        TEST_ASSERT_EQUAL_STRING("{\"pickup_enabled\":true}\n", hal.files["/settings.json"].c_str());
    }
}

static void test_settings_no_write_when_nothing_changed() {
    FakeHal hal;
    hal.files["/config.json"] = settingsConfig();
    hal.setAllAnalog(2000);
    App app(hal);
    app.setup();
    run(hal, app, 200);
    TEST_ASSERT_EQUAL(0, hal.fileWrites);
    openSettings(hal, app);
    turnEnc(hal, app, 1);
    turnEnc(hal, app, -1);
    longHold(hal, app);
    TEST_ASSERT_EQUAL(0, hal.fileWrites);
    // Reset to config with nothing to reset: no write, no remove
    TEST_ASSERT_TRUE(app.settings().resetToConfig());
    TEST_ASSERT_EQUAL(0, hal.fileWrites);
    TEST_ASSERT_EQUAL(0, hal.fileRemoves);
    // setting the value already in force writes nothing
    TEST_ASSERT_TRUE(app.settings().set(0, app.settings().value(0)));
    TEST_ASSERT_EQUAL(0, hal.fileWrites);
    // one real change: one write
    TEST_ASSERT_TRUE(app.settings().set(0, 0));
    TEST_ASSERT_EQUAL(1, hal.fileWrites);
}

// With no /settings.json and the default config, nothing about MIDI changes: the switch
// starts on and each group's mode applies (the other pickup tests cover the behaviour).
static void test_settings_defaults_keep_behaviour() {
    FakeHal hal;
    App app(hal);
    app.setup();
    TEST_ASSERT_TRUE(app.engine().pickupEnabled());
    TEST_ASSERT_TRUE(app.config().pickupIndicator);
    TEST_ASSERT_FALSE(app.settings().anyOverridden());
    TEST_ASSERT_EQUAL(0, (int)hal.files.count("/settings.json"));
}

static void test_example_config_end_to_end() {
    std::string json = readExample();
    TEST_ASSERT_FALSE_MESSAGE(json.empty(), "hardware/density-proto/board/config.json not found");
    FakeHal hal;
    hal.files["/config.json"] = json;
    hal.setAllAnalog(40);            // everything at minimum
    hal.setAnalog(17, 0); hal.setAnalog(18, 0);   // pedals unplugged
    App app(hal);
    app.setup();
    TEST_ASSERT_EQUAL_STRING("", app.message().c_str());
    TEST_ASSERT_EQUAL(4, app.config().numBanks);

    // Idle: nothing is sent. Run past the start-up rainbow (30 ms boot window + its run), so
    // the LEDs below show the normal behaviour.
    run(hal, app, 500 + int(BootAnimation::kDurationMs));
    TEST_ASSERT_FALSE(app.bootAnimationActive());
    TEST_ASSERT_EQUAL(0, (int)hal.sent.size());

    // Bank 1: knob 3 (id 2) sends CC 18, up to full.
    sweep(hal, app, 2, 4055);
    const MidiMsg* m = lastSent(hal, MidiType::CC, 18);
    TEST_ASSERT_NOT_NULL(m);
    TEST_ASSERT_EQUAL(127, m->value);
    TEST_ASSERT_EQUAL(1, m->channel);

    // Its pad's LED (pad 3, id 2) is lit in bank 1's hue (120 = green).
    Rgb c = hal.leds[2];
    TEST_ASSERT_TRUE(c.g > 60);
    TEST_ASSERT_TRUE(c.g > c.r && c.g > c.b);
    // An untouched knob's pad is much dimmer.
    TEST_ASSERT_TRUE(hal.leds[5].g < c.g / 2);

    // Press pad 18 (id 17): selects bank 2.
    hal.clearSent();
    hal.setPad(17, true);  run(hal, app, 30);
    hal.setPad(17, false); run(hal, app, 30);
    TEST_ASSERT_EQUAL(1, app.engine().bank());
    TEST_ASSERT_EQUAL(0, (int)hal.sent.size());   // a bank change alone sends nothing

    // In bank 2 knob 3's stored value is still its boot value (0); the knob is at full,
    // so it is not picked up: sends nothing while moving until it reaches the stored value.
    AnalogState st = app.engine().analog(2);
    TEST_ASSERT_FALSE(st.pickedUp);
    TEST_ASSERT_EQUAL(-1, st.direction);
    sweep(hal, app, 2, 2000);
    TEST_ASSERT_EQUAL(0, (int)hal.sent.size());
    sweep(hal, app, 2, 40);                        // reaches stored 0: picks up
    TEST_ASSERT_TRUE(app.engine().analog(2).pickedUp);
    sweep(hal, app, 2, 2048);
    m = lastSent(hal, MidiType::CC, 34);           // 16 + 2 + bank_offset 16
    TEST_ASSERT_NOT_NULL(m);
    TEST_ASSERT_INT_WITHIN(2, 63, m->value);

    // Back to bank 1: stored value there is still full.
    hal.setPad(16, true);  run(hal, app, 30);
    hal.setPad(16, false); run(hal, app, 30);
    TEST_ASSERT_EQUAL(0, app.engine().bank());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, app.engine().analog(2).stored);
    TEST_ASSERT_FALSE(app.engine().analog(2).pickedUp);

    // Host changes knob 5 (id 4, CC 20) in bank 1: stored follows, knob needs picking up.
    hal.injectCC(1, 20, 100);
    run(hal, app, 20);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100 / 127.0f, app.engine().analog(4).stored);
    TEST_ASSERT_FALSE(app.engine().analog(4).pickedUp);

    // The fader is shared: sends CC 7 in any bank, no pickup needed after a bank change.
    hal.clearSent();
    sweep(hal, app, 16, 3000);
    TEST_ASSERT_NOT_NULL(lastSent(hal, MidiType::CC, 7));

    // Displays were drawn and the LEDs were shown.
    TEST_ASSERT_TRUE(hal.fakeDisplay(0).flushes > 0);
    TEST_ASSERT_TRUE(hal.showCount > 0);
    // One poll per loop pass.
    TEST_ASSERT_TRUE(hal.pollCount > 1000);
}

static void test_calibration_file_is_applied_at_start() {
    FakeHal hal;
    hal.files["/cal.json"] = "{\"pedals\":[[500,3000],[0,0]]}";
    App app(hal);
    app.setup();
    AnalogCal c = app.engine().calibration(17);
    TEST_ASSERT_EQUAL(500, c.rawMin);
    TEST_ASSERT_EQUAL(3000, c.rawMax);
}


// ---------------------------------------------------------------- start-up rainbow

static int sum(const Rgb& c) { return c.r + c.g + c.b; }

// The rainbow on a given board: nothing lit in the boot window, then one run along the lit
// pads in pad order, then normal LEDs. Returns the time (ms after setup) it ended.
static uint32_t checkRainbowRun(FakeHal& hal, App& app) {
    const uint8_t nPads = hal.hw.numPads, nLit = hal.hw.litPads();
    TEST_ASSERT_TRUE(app.bootAnimationActive());
    // Boot window: every pad dark, and that dark frame was shown.
    const uint32_t bootMs = Engine::kBootUs / 1000;
    for (uint32_t t = 0; t + 1 < bootMs; ++t) {
        run(hal, app, 1);
        for (uint8_t p = 0; p < nPads; ++p) TEST_ASSERT_EQUAL_MESSAGE(0, sum(hal.leds[p]), "lit before the rainbow");
    }
    TEST_ASSERT_TRUE(hal.showCount > 0);

    int maxV[kMaxPads] = {};
    uint32_t peakAt[kMaxPads] = {};
    uint32_t t = bootMs - 1, end = 0;
    while (app.bootAnimationActive()) {
        TEST_ASSERT_TRUE_MESSAGE(t < 3000, "rainbow never ended");
        run(hal, app, 1);
        ++t;
        if (!app.bootAnimationActive()) { end = t; break; }
        for (uint8_t p = 0; p < nPads; ++p) {
            const int v = sum(hal.leds[p]);
            if (p >= nLit) TEST_ASSERT_EQUAL_MESSAGE(0, v, "a pad without a light was set");
            if (v > maxV[p]) { maxV[p] = v; peakAt[p] = t; }
        }
    }
    // Every lit pad reached full brightness (x led_brightness 0.5: one channel ~128 at least).
    for (uint8_t p = 0; p < nLit; ++p) TEST_ASSERT_TRUE_MESSAGE(maxV[p] >= 120, "a lit pad was never lit");
    // In pad order: each pad peaks no earlier than the one before.
    for (uint8_t p = 1; p < nLit; ++p) TEST_ASSERT_TRUE_MESSAGE(peakAt[p] >= peakAt[p - 1], "not in pad order");
    // Length: about kDurationMs after the boot window, whatever the pad count.
    TEST_ASSERT_UINT32_WITHIN(5, bootMs + BootAnimation::kDurationMs, end);
    return end;
}

static void test_boot_rainbow_runs_once_on_prototype() {
    FakeHal hal;
    hal.files["/config.json"] = readExample();
    hal.setAllAnalog(40);
    hal.setAnalog(17, 0); hal.setAnalog(18, 0);
    App app(hal);
    app.setup();
    checkRainbowRun(hal, app);
    // It does not come back.
    run(hal, app, 3000);
    TEST_ASSERT_FALSE(app.bootAnimationActive());
}

// The hand-over leaves no stale colours: right after the run the LEDs are exactly what the
// same device with the rainbow switched off shows.
static void test_boot_rainbow_hands_over_cleanly() {
    std::string json = readExample();
    FakeHal a, b;
    a.files["/config.json"] = json;
    b.files["/config.json"] = json.substr(0, json.find('{') + 1) + "\"boot_animation\": false," + json.substr(json.find('{') + 1);
    for (FakeHal* h : {&a, &b}) { h->setAllAnalog(40); h->setAnalog(2, 3000); h->setAnalog(17, 0); h->setAnalog(18, 0); }
    App appA(a), appB(b);
    appA.setup();
    appB.setup();
    TEST_ASSERT_EQUAL_STRING("", appB.message().c_str());
    TEST_ASSERT_FALSE(appB.bootAnimationActive());
    run(a, appA, 10);
    run(b, appB, 10);
    // Switched off: the normal LEDs from the start (knob 3's pad shows its level).
    TEST_ASSERT_TRUE(sum(b.leds[2]) > 0);
    TEST_ASSERT_EQUAL(0, sum(a.leds[2]));
    while (appA.bootAnimationActive()) { run(a, appA, 1); run(b, appB, 1); }
    run(a, appA, 1);
    run(b, appB, 1);
    for (uint8_t p = 0; p < 20; ++p) {
        TEST_ASSERT_EQUAL_MESSAGE(b.leds[p].r, a.leds[p].r, "stale colour after the rainbow");
        TEST_ASSERT_EQUAL(b.leds[p].g, a.leds[p].g);
        TEST_ASSERT_EQUAL(b.leds[p].b, a.leds[p].b);
    }
}

// Controls and MIDI work underneath: a knob turned and a pad pressed during the rainbow send,
// and MIDI from the host is taken.
static void test_boot_rainbow_midi_still_works() {
    FakeHal hal;
    hal.files["/config.json"] = readExample();
    hal.setAllAnalog(40);
    hal.setAnalog(17, 0); hal.setAnalog(18, 0);
    App app(hal);
    app.setup();
    run(hal, app, 100);
    TEST_ASSERT_TRUE(app.bootAnimationActive());
    glide(hal, app, 2, 4055, 300);                 // knob 3: CC 18
    hal.setPad(0, true);  run(hal, app, 20);       // pad 1: toggle note 36
    hal.setPad(0, false); run(hal, app, 20);
    hal.injectCC(1, 20, 100);                      // host sets knob 5
    run(hal, app, 20);
    TEST_ASSERT_TRUE(app.bootAnimationActive());   // all of that inside the rainbow
    const MidiMsg* m = lastSent(hal, MidiType::CC, 18);
    TEST_ASSERT_NOT_NULL(m);
    TEST_ASSERT_EQUAL(127, m->value);
    m = lastSent(hal, MidiType::Note, 36);
    TEST_ASSERT_NOT_NULL(m);
    TEST_ASSERT_EQUAL(127, m->value);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100 / 127.0f, app.engine().analog(4).stored);
}

static void test_boot_rainbow_large_b3_skips_unlit_pads() {
    FakeHal hal;
    hal.hw = boards::makeHardwareInfo(boards::kLargeB3);
    TEST_ASSERT_EQUAL(108, hal.hw.litPads());
    std::unique_ptr<App> app(new App(hal));   // about 40 kB of Config: not on the stack
    app->setup();
    checkRainbowRun(hal, *app);
}

static void test_boot_rainbow_colours() {
    // Prototype: block of 4 pads; pad 1 red, the hue runs once round the wheel.
    TEST_ASSERT_EQUAL_FLOAT(4.0f, BootAnimation::blockWidth(20));
    TEST_ASSERT_EQUAL_FLOAT(8.0f, BootAnimation::blockWidth(108));
    TEST_ASSERT_EQUAL_FLOAT(3.0f, BootAnimation::blockWidth(5));
    for (uint8_t p = 0; p < 20; ++p) {
        TEST_ASSERT_EQUAL_FLOAT(0, BootAnimation::color(p, 20, 0).v);   // starts dark
        TEST_ASSERT_FLOAT_WITHIN(0.01f, 0, BootAnimation::color(p, 20, BootAnimation::kDurationMs - 1).v);   // ends dark
        TEST_ASSERT_FLOAT_WITHIN(0.01f, 18.0f * p, BootAnimation::color(p, 20, 600).h);
    }
    TEST_ASSERT_EQUAL_FLOAT(0, BootAnimation::color(20, 20, 600).v);   // beyond the lit pads
    // Half way the block is on the middle pads, full brightness, soft towards its ends.
    const uint32_t mid = BootAnimation::kDurationMs / 2;
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, BootAnimation::color(9, 20, mid).v);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, BootAnimation::color(10, 20, mid).v);
    const float edge = BootAnimation::color(12, 20, mid).v;
    TEST_ASSERT_TRUE(edge > 0.0f && edge < 1.0f);
    TEST_ASSERT_EQUAL_FLOAT(0, BootAnimation::color(0, 20, mid).v);
    TEST_ASSERT_EQUAL_FLOAT(0, BootAnimation::color(19, 20, mid).v);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_missing_config_uses_defaults_and_says_so);
    RUN_TEST(test_bad_config_reports_error);
    RUN_TEST(test_config_range_error_detail_visible);
    RUN_TEST(test_pedal_calibration_ignores_spike);
    RUN_TEST(test_pedal_calibration_cancel_sends_nothing);
    RUN_TEST(test_cal_file_before_boot_sends_nothing);
    RUN_TEST(test_bank_select_pad_with_send_tells_host);
    RUN_TEST(test_bank_change_while_knob_moving_waits_for_pickup);
    RUN_TEST(test_example_config_end_to_end);
    RUN_TEST(test_pickup_indicator_on_blinks);
    RUN_TEST(test_pickup_indicator_off_keeps_pickup_without_blinking);
    RUN_TEST(test_calibration_file_is_applied_at_start);
    RUN_TEST(test_settings_pickup_off_sends_at_once);
    RUN_TEST(test_settings_pickup_light_off_stops_blink);
    RUN_TEST(test_settings_precedence_over_config);
    RUN_TEST(test_settings_reset_to_config);
    RUN_TEST(test_settings_file_unknown_and_corrupt);
    RUN_TEST(test_settings_no_write_when_nothing_changed);
    RUN_TEST(test_settings_defaults_keep_behaviour);
    RUN_TEST(test_boot_rainbow_runs_once_on_prototype);
    RUN_TEST(test_boot_rainbow_hands_over_cleanly);
    RUN_TEST(test_boot_rainbow_midi_still_works);
    RUN_TEST(test_boot_rainbow_large_b3_skips_unlit_pads);
    RUN_TEST(test_boot_rainbow_colours);
    return UNITY_END();
}
