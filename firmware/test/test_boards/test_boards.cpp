// Board descriptions (lib/core/src/boards/) and the Large B3 starter config, end to end on
// FakeHal: a board with 43 analog controls, 115 pads, 5 encoders and 4 displays.
#include <unity.h>
#include <fstream>
#include <sstream>
#include "../../lib/core/src/density_app.h"
#include "../../lib/core/src/boards/boards.h"
#include "../../lib/core/src/config_loader.h"
#include "fake_hal.h"

using namespace density;

// The Large B3 starter config sits with its simulator layout in web/boards/ (the board has no
// hardware folder yet). PlatformIO runs tests from firmware/.
static std::string readFile(const char* name) {
    std::string here = __FILE__;
    std::string src = here.substr(0, here.find_last_of('/') + 1);
    for (const std::string& dir : {std::string("../web/boards/"), src + "../../../web/boards/"}) {
        std::ifstream f(dir + name);
        if (f) { std::stringstream ss; ss << f.rdbuf(); return ss.str(); }
    }
    return "";
}

static void run(FakeHal& hal, App& app, int ms) {
    for (int i = 0; i < ms; ++i) { hal.advance(1); app.loop(); }
}

static void sweep(FakeHal& hal, App& app, AnalogId a, int to, int stepsMs = 200) {
    int from = hal.raw[a];
    for (int i = 1; i <= stepsMs; ++i) {
        hal.setAnalog(a, uint16_t(from + (to - from) * i / stepsMs));
        hal.advance(1);
        app.loop();
    }
    run(hal, app, 50);
}

void setUp() {}
void tearDown() {}

void test_prototype_description_matches_fake_hal() {
    FakeHal ref;   // the prototype as the other tests know it
    HardwareInfo hw = boards::makeHardwareInfo(boards::kProto);
    TEST_ASSERT_EQUAL(ref.hw.numKnobs, hw.numKnobs);
    TEST_ASSERT_EQUAL(ref.hw.numFaders, hw.numFaders);
    TEST_ASSERT_EQUAL(ref.hw.numPedals, hw.numPedals);
    TEST_ASSERT_EQUAL(ref.hw.numPads, hw.numPads);
    TEST_ASSERT_EQUAL(ref.hw.numEncoders, hw.numEncoders);
    TEST_ASSERT_EQUAL(ref.hw.numDisplays, hw.numDisplays);
    for (uint8_t a = 0; a < kMaxAnalog; ++a) TEST_ASSERT_EQUAL(ref.hw.padUnder[a], hw.padUnder[a]);
}

void test_large_b3_description() {
    const boards::BoardDesc& d = boards::kLargeB3;
    TEST_ASSERT_EQUAL(28, d.numKnobs);
    TEST_ASSERT_EQUAL(13, d.numFaders);
    TEST_ASSERT_EQUAL(2, d.numPedals);
    TEST_ASSERT_EQUAL(115, d.numPads);
    TEST_ASSERT_EQUAL(108, d.numLitPads);
    TEST_ASSERT_EQUAL(5, d.numEncoders);
    TEST_ASSERT_EQUAL(4, d.numDisplays);
    HardwareInfo hw = boards::makeHardwareInfo(d);
    TEST_ASSERT_EQUAL(0, hw.padUnder[0]);      // knob1 -> pad1
    TEST_ASSERT_EQUAL(kNone, hw.padUnder[8]);  // knob9 (above return 1's fader): no pad
    TEST_ASSERT_EQUAL(64, hw.padUnder[12]);    // knob13 -> pad65
    TEST_ASSERT_EQUAL(79, hw.padUnder[27]);    // knob28 -> pad80
    TEST_ASSERT_EQUAL(kNone, hw.padUnder[28]); // fader1
    TEST_ASSERT_TRUE(boards::find("density_large_b3") == &boards::kLargeB3);
    TEST_ASSERT_TRUE(boards::find("nope") == nullptr);
}

void test_large_b3_starter_config_end_to_end() {
    std::string json = readFile("large_b3.config.json");
    TEST_ASSERT_FALSE_MESSAGE(json.empty(), "web/boards/large_b3.config.json not found");
    FakeHal hal;
    hal.hw = boards::makeHardwareInfo(boards::kLargeB3);
    for (AnalogId a = 0; a < hal.hw.numAnalog(); ++a) hal.setAnalog(a, 40);
    hal.setAnalog(41, 0);
    hal.setAnalog(42, 0);
    hal.files["/config.json"] = json;
    std::unique_ptr<App> app(new App(hal));   // about 40 kB of Config: not on the stack
    app->setup();
    TEST_ASSERT_EQUAL_STRING("", app->message().c_str());
    TEST_ASSERT_EQUAL(0, configWarnings(app->config(), hal.hw).size());
    run(hal, *app, 300);
    hal.sent.clear();

    sweep(hal, *app, 27, 4055);   // knob28: ch2 CC 35
    bool found = false;
    for (auto& m : hal.sent) found |= m.type == MidiType::CC && m.channel == 2 && m.number == 35 && m.value == 127;
    TEST_ASSERT_TRUE(found);

    // encoders 2-5 pressed and turned: the UI (encoder 1 only) does not move
    uint8_t page = app->ui().pageIndex();
    for (uint8_t e = 1; e < 5; ++e) { hal.turn(e, 3); hal.setEncoderPressed(e, true); }
    run(hal, *app, 800);
    for (uint8_t e = 1; e < 5; ++e) hal.setEncoderPressed(e, false);
    run(hal, *app, 50);
    TEST_ASSERT_EQUAL(page, app->ui().pageIndex());
    TEST_ASSERT_FALSE(app->ui().editing());

    // displays 3 and 4 are never drawn; 1 and 2 are
    TEST_ASSERT_TRUE(hal.fakeDisplay(0).flushes > 0);
    TEST_ASSERT_TRUE(hal.fakeDisplay(1).flushes > 0);
    TEST_ASSERT_EQUAL(0, hal.fakeDisplay(2).flushes);
    TEST_ASSERT_EQUAL(0, hal.fakeDisplay(3).flushes);
}

void test_large_b3_builtin_defaults() {
    FakeHal hal;
    hal.hw = boards::makeHardwareInfo(boards::kLargeB3);
    std::unique_ptr<App> app(new App(hal));
    app->setup();   // no config.json: built-in setup on 43 controls and 115 pads
    const Config& c = app->config();
    TEST_ASSERT_EQUAL(16 + 42, c.analog[42][0].addr.number);   // pedal2: CC 58
    TEST_ASSERT_EQUAL(36 + 115 - 24 - 1, c.pads[114][0].addr.number);   // 91 unpaired pads: notes 36-126
    TEST_ASSERT_EQUAL(0, configWarnings(c, hal.hw).size());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_prototype_description_matches_fake_hal);
    RUN_TEST(test_large_b3_description);
    RUN_TEST(test_large_b3_starter_config_end_to_end);
    RUN_TEST(test_large_b3_builtin_defaults);
    return UNITY_END();
}
