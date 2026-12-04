// The Live labels protocol, controller side (LIVE_SYSEX.md): SysEx reassembly (sysex.h), the
// byte layouts (live_protocol.h) against the examples shared with ImproControl
// (test/live_sysex_examples.json), the label store (labels.h), HELLO (live_link.h), and the
// whole path through density::App onto display 1.
#include <unity.h>
#include <ArduinoJson.h>
#include <fstream>
#include <sstream>
#include <string>
#include <algorithm>
#include <vector>
#include "fake_hal.h"
#include "boards/boards.h"
#include "../../lib/core/src/sysex.h"
#include "../../lib/core/src/live_protocol.h"
#include "../../lib/core/src/labels.h"
#include "../../lib/core/src/live_link.h"
#include "../../lib/core/src/density_app.h"

using namespace density;
using Bytes = std::vector<uint8_t>;

void setUp() {}
void tearDown() {}

static std::string readFile(const char* name) {
    std::string here = __FILE__;
    std::string dir = here.substr(0, here.find_last_of('/') + 1);
    // test/ holds the shared SysEx examples; the prototype's configs are in hardware/density-proto/board/.
    for (const std::string& p : {std::string("test/") + name, dir + "../" + name,
                                 std::string("../hardware/density-proto/board/") + name,
                                 dir + "../../../hardware/density-proto/board/" + name}) {
        std::ifstream f(p);
        if (f) {
            std::stringstream ss;
            ss << f.rdbuf();
            return ss.str();
        }
    }
    return "";
}

static Bytes hex(const char* s) {
    Bytes out;
    std::istringstream in(s);
    std::string tok;
    while (in >> tok) out.push_back(uint8_t(std::stoul(tok, nullptr, 16)));
    return out;
}

static Bytes label(uint8_t bank, live::Kind k, uint8_t index, uint8_t group, const char* text) {
    uint8_t b[kMaxSysEx];
    size_t n = live::encodeLabel(b, sizeof b, bank, k, index, group, text);
    return Bytes(b, b + n);
}
static Bytes value(uint8_t bank, uint8_t control, const char* text) {
    uint8_t b[kMaxSysEx];
    size_t n = live::encodeValue(b, sizeof b, bank, control, text);
    return Bytes(b, b + n);
}

// Feeds bytes to an assembler; returns every complete message.
template <size_t N>
static std::vector<Bytes> feedAll(SysExAssembler<N>& sx, const Bytes& in) {
    std::vector<Bytes> out;
    for (uint8_t b : in)
        if (sx.feed(b)) out.emplace_back(sx.data(), sx.data() + sx.size());
    return out;
}

// ---------------------------------------------------------------- reassembly

void test_sysex_whole_message() {
    SysExAssembler<kMaxSysEx> sx;
    Bytes m = label(0, live::Kind::Group, 1, live::kNoGroup, "Echo");
    auto got = feedAll(sx, m);
    TEST_ASSERT_EQUAL(1, got.size());
    TEST_ASSERT_TRUE(got[0] == m);
}

// USB-MIDI splits a message into 3-byte packets; the assembler sees bytes in pieces, with
// a channel message (outside the SysEx) before and after.
void test_sysex_split_across_packets_and_channel_bytes_outside() {
    SysExAssembler<kMaxSysEx> sx;
    Bytes m = value(0, 5, "-12.0 dB");
    Bytes stream = {0xB0, 16, 64};   // a CC before: ignored by the assembler
    stream.insert(stream.end(), m.begin(), m.end());
    stream.insert(stream.end(), {0x90, 36, 127});
    std::vector<Bytes> got;
    for (size_t i = 0; i < stream.size(); i += 3) {
        Bytes part(stream.begin() + i, stream.begin() + std::min(stream.size(), i + 3));
        auto g = feedAll(sx, part);
        got.insert(got.end(), g.begin(), g.end());
    }
    TEST_ASSERT_EQUAL(1, got.size());
    TEST_ASSERT_TRUE(got[0] == m);
    TEST_ASSERT_FALSE(sx.inMessage());
}

void test_sysex_realtime_bytes_inside_are_ignored() {
    SysExAssembler<kMaxSysEx> sx;
    Bytes m = label(2, live::Kind::Title, 0, live::kNoGroup, "Sends");
    Bytes stream;
    for (size_t i = 0; i < m.size(); ++i) {
        stream.push_back(m[i]);
        if (i % 2 == 0) stream.push_back(0xF8);   // clock
        if (i == 4) stream.push_back(0xFE);       // active sensing
    }
    auto got = feedAll(sx, stream);
    TEST_ASSERT_EQUAL(1, got.size());
    TEST_ASSERT_TRUE(got[0] == m);
}

void test_sysex_oversize_dropped_then_next_ok() {
    SysExAssembler<kMaxSysEx> sx;
    Bytes big = {0xF0, 0x7D, 0x44, 0x6E, 0x01, 0x01, 0, 2, 0, 0x7F};
    while (big.size() < kMaxSysEx + 20) big.push_back('x');
    big.push_back(0xF7);
    Bytes ok = label(0, live::Kind::Control, 0, 0, "Freq");
    Bytes stream = big;
    stream.insert(stream.end(), ok.begin(), ok.end());
    auto got = feedAll(sx, stream);
    TEST_ASSERT_EQUAL(1, got.size());
    TEST_ASSERT_TRUE(got[0] == ok);
    TEST_ASSERT_EQUAL(1, sx.oversize());
    // Exactly kMaxSysEx bytes still fits.
    Bytes edge = {0xF0};
    while (edge.size() < kMaxSysEx - 1) edge.push_back(0x20);
    edge.push_back(0xF7);
    TEST_ASSERT_EQUAL(1, feedAll(sx, edge).size());
}

void test_sysex_truncated_by_status_or_new_start() {
    SysExAssembler<kMaxSysEx> sx;
    Bytes m = label(0, live::Kind::Group, 0, live::kNoGroup, "Reverb");
    Bytes cut(m.begin(), m.begin() + 8);           // no F7 ...
    Bytes stream = cut;
    stream.insert(stream.end(), {0xB0, 20, 1});    // ... a CC status byte ends it: dropped
    stream.insert(stream.end(), cut.begin(), cut.end());
    stream.insert(stream.end(), m.begin(), m.end());   // a new F0 ends the second one: dropped
    auto got = feedAll(sx, stream);
    TEST_ASSERT_EQUAL(1, got.size());
    TEST_ASSERT_TRUE(got[0] == m);
    TEST_ASSERT_EQUAL(2, sx.truncated());
    // An F7 with no F0: nothing.
    TEST_ASSERT_EQUAL(0, feedAll(sx, Bytes{0x41, 0x42, 0xF7}).size());
}

void test_sysex_ring_holds_and_refuses_when_full() {
    SysExRing<2, kMaxSysEx> r;
    Bytes a = {0xF0, 1, 0xF7}, b = {0xF0, 2, 0xF7}, c = {0xF0, 3, 0xF7};
    TEST_ASSERT_TRUE(r.push(a.data(), a.size()));
    TEST_ASSERT_TRUE(r.push(b.data(), b.size()));
    TEST_ASSERT_FALSE(r.push(c.data(), c.size()));
    uint8_t out[kMaxSysEx];
    TEST_ASSERT_EQUAL(3, r.pop(out, sizeof out));
    TEST_ASSERT_EQUAL(1, out[1]);
    TEST_ASSERT_EQUAL(0, r.pop(out, 2));   // does not fit: dropped
    TEST_ASSERT_TRUE(r.empty());
}

// ---------------------------------------------------------------- byte layouts (shared examples)

static live::Kind kindOf(const char* s) {
    std::string k = s ? s : "";
    if (k == "group") return live::Kind::Group;
    if (k == "control") return live::Kind::Control;
    if (k == "pad") return live::Kind::Pad;
    return live::Kind::Title;
}

static Bytes encodeJson(JsonObjectConst m) {
    uint8_t b[kMaxSysEx];
    size_t n = 0;
    std::string cmd = m["command"].as<const char*>();
    if (cmd == "label")
        n = live::encodeLabel(b, sizeof b, m["bank"], kindOf(m["kind"]), m["index"], m["group"], m["text"]);
    else if (cmd == "value")
        n = live::encodeValue(b, sizeof b, m["bank"], m["control"], m["text"]);
    else if (cmd == "clear")
        n = live::encodeClear(b, sizeof b);
    else if (cmd == "hello")
        n = live::encodeHello(b, sizeof b, m["name_chars"]);
    return Bytes(b, b + n);
}

static void checkDecoded(const live::Message& d, JsonObjectConst m, const char* name) {
    std::string cmd = m["command"].as<const char*>();
    if (cmd == "label") {
        TEST_ASSERT_EQUAL_MESSAGE(live::kLabel, d.command, name);
        TEST_ASSERT_EQUAL_MESSAGE(m["bank"].as<int>(), d.bank, name);
        TEST_ASSERT_EQUAL_MESSAGE(int(kindOf(m["kind"])), int(d.kind), name);
        TEST_ASSERT_EQUAL_MESSAGE(m["index"].as<int>(), d.index, name);
        TEST_ASSERT_EQUAL_MESSAGE(m["group"].as<int>(), d.group, name);
        TEST_ASSERT_EQUAL_STRING_MESSAGE(m["text"].as<const char*>(), d.text, name);
    } else if (cmd == "value") {
        TEST_ASSERT_EQUAL_MESSAGE(live::kValue, d.command, name);
        TEST_ASSERT_EQUAL_MESSAGE(m["bank"].as<int>(), d.bank, name);
        TEST_ASSERT_EQUAL_MESSAGE(m["control"].as<int>(), d.index, name);
        TEST_ASSERT_EQUAL_STRING_MESSAGE(m["text"].as<const char*>(), d.text, name);
    } else if (cmd == "clear") {
        TEST_ASSERT_EQUAL_MESSAGE(live::kClear, d.command, name);
    } else if (cmd == "hello") {
        TEST_ASSERT_EQUAL_MESSAGE(live::kHello, d.command, name);
        TEST_ASSERT_EQUAL_MESSAGE(m["name_chars"].as<int>(), d.nameChars, name);
    } else {
        TEST_FAIL_MESSAGE(name);
    }
}

void test_protocol_matches_shared_examples() {
    std::string text = readFile("live_sysex_examples.json");
    TEST_ASSERT_FALSE_MESSAGE(text.empty(), "test/live_sysex_examples.json not found");
    JsonDocument doc;
    TEST_ASSERT_FALSE(deserializeJson(doc, text));
    TEST_ASSERT_EQUAL(live::kVersion, doc["version"].as<int>());
    int n = 0;
    for (JsonObjectConst ex : doc["examples"].as<JsonArrayConst>()) {
        const char* name = ex["name"];
        Bytes want = hex(ex["bytes"]);
        TEST_ASSERT_TRUE_MESSAGE(want.size() <= kMaxSysEx, name);
        Bytes got = encodeJson(ex["message"]);
        TEST_ASSERT_EQUAL_MESSAGE(want.size(), got.size(), name);
        TEST_ASSERT_EQUAL_HEX8_ARRAY_MESSAGE(want.data(), got.data(), want.size(), name);
        live::Message d;
        TEST_ASSERT_EQUAL_MESSAGE(int(live::Decoded::Ok), int(live::decode(want.data(), want.size(), d)), name);
        checkDecoded(d, ex["message"], name);
        ++n;
    }
    TEST_ASSERT_TRUE(n >= 10);
    for (JsonObjectConst ex : doc["read"].as<JsonArrayConst>()) {
        Bytes b = hex(ex["bytes"]);
        live::Message d;
        TEST_ASSERT_EQUAL_MESSAGE(int(live::Decoded::Ok), int(live::decode(b.data(), b.size(), d)), ex["name"]);
        checkDecoded(d, ex["message"], ex["name"]);
    }
    for (JsonObjectConst ex : doc["rejected"].as<JsonArrayConst>()) {
        Bytes b = hex(ex["bytes"]);
        live::Message d;
        TEST_ASSERT_NOT_EQUAL_MESSAGE(int(live::Decoded::Ok), int(live::decode(b.data(), b.size(), d)), ex["name"]);
    }
}

void test_protocol_longest_message_fits() {
    Bytes m = label(127, live::Kind::Pad, 127, 126, "0123456789ABCDEFGHIJ");   // text cut to 16
    TEST_ASSERT_EQUAL(27, m.size());
    TEST_ASSERT_TRUE(m.size() <= kMaxSysEx);
}

// ---------------------------------------------------------------- label store

static live::Message decoded(const Bytes& b) {
    live::Message m;
    live::decode(b.data(), b.size(), m);
    return m;
}

void test_store_sets_reads_and_clears() {
    LabelStore s;
    s.init(4, 19, 20);
    TEST_ASSERT_FALSE(s.any());
    TEST_ASSERT_TRUE(s.apply(decoded(label(0, live::Kind::Title, 0, live::kNoGroup, "FX"))));
    TEST_ASSERT_TRUE(s.apply(decoded(label(0, live::Kind::Group, 1, live::kNoGroup, "Echo"))));
    TEST_ASSERT_TRUE(s.apply(decoded(label(0, live::Kind::Control, 5, 1, "Feedback"))));
    TEST_ASSERT_TRUE(s.apply(decoded(label(0, live::Kind::Pad, 7, 1, "Reverse"))));
    TEST_ASSERT_TRUE(s.apply(decoded(value(0, 5, "35 %"))));
    TEST_ASSERT_EQUAL_STRING("FX", s.title(0));
    TEST_ASSERT_EQUAL_STRING("Echo", s.group(0, 1));
    TEST_ASSERT_EQUAL_STRING("Feedback", s.control(0, 5));
    TEST_ASSERT_EQUAL(1, s.controlGroup(0, 5));
    TEST_ASSERT_EQUAL_STRING("Reverse", s.pad(0, 7));
    TEST_ASSERT_EQUAL(1, s.padGroup(0, 7));
    TEST_ASSERT_EQUAL_STRING("35 %", s.value(0, 5));
    TEST_ASSERT_EQUAL_STRING("", s.control(1, 5));
    TEST_ASSERT_EQUAL(kNone, s.controlGroup(0, 6));
    TEST_ASSERT_TRUE(s.hasNames(0));
    TEST_ASSERT_FALSE(s.hasNames(1));

    // The same again changes nothing (idempotent); an empty text removes one label.
    TEST_ASSERT_FALSE(s.apply(decoded(label(0, live::Kind::Group, 1, live::kNoGroup, "Echo"))));
    for (auto b : {label(0, live::Kind::Title, 0, live::kNoGroup, ""), label(0, live::Kind::Group, 1, live::kNoGroup, ""),
                   label(0, live::Kind::Control, 5, live::kNoGroup, "")})
        s.apply(decoded(b));
    TEST_ASSERT_TRUE(s.hasNames(0));   // the pad is still named
    s.apply(decoded(label(0, live::Kind::Pad, 7, 1, "")));
    TEST_ASSERT_FALSE(s.hasNames(0));
    TEST_ASSERT_EQUAL_STRING("35 %", s.value(0, 5));   // values are not names

    s.apply(decoded(label(3, live::Kind::Group, 0, live::kNoGroup, "Tracks 1-4")));
    uint8_t clr[8];
    size_t n = live::encodeClear(clr, sizeof clr);
    TEST_ASSERT_TRUE(s.apply(decoded(Bytes(clr, clr + n))));
    TEST_ASSERT_FALSE(s.any());
    TEST_ASSERT_EQUAL_STRING("", s.value(0, 5));
}

void test_store_ignores_what_the_board_does_not_have() {
    LabelStore s;
    s.init(4, 19, 20);
    TEST_ASSERT_FALSE(s.apply(decoded(label(4, live::Kind::Title, 0, live::kNoGroup, "Bank 5"))));
    TEST_ASSERT_FALSE(s.apply(decoded(label(0, live::Kind::Control, 19, 0, "No such"))));
    TEST_ASSERT_FALSE(s.apply(decoded(label(0, live::Kind::Pad, 114, 9, "Large only"))));
    TEST_ASSERT_FALSE(s.apply(decoded(label(0, live::Kind::Group, LabelStore::kGroups, live::kNoGroup, "G9"))));
    TEST_ASSERT_FALSE(s.apply(decoded(value(0, 30, "x"))));
    TEST_ASSERT_FALSE(s.any());
}

void test_store_size_in_ram() {
    LabelStore proto, large;
    proto.init(4, 19, 20);   // prototype, config.live.json: 4 banks
    const auto& b3 = boards::kLargeB3;
    HardwareInfo hw = boards::makeHardwareInfo(b3);
    large.init(4, hw.numAnalog(), hw.numPads);
    LabelStore large8;
    large8.init(kMaxBanks, hw.numAnalog(), hw.numPads);
    char msg[160];
    snprintf(msg, sizeof msg, "label store: prototype 4 banks %u B; Large B3 4 banks %u B, 8 banks %u B",
             unsigned(proto.bytes()), unsigned(large.bytes()), unsigned(large8.bytes()));
    TEST_MESSAGE(msg);
    TEST_ASSERT_EQUAL(4 * (1 + 8 + 2 * 19 + 20) * 17 + 4 * (19 + 20) + 4 * 2, proto.bytes());
    TEST_ASSERT_TRUE(large8.bytes() < 32 * 1024);
}

// ---------------------------------------------------------------- hello

static bool isHello(const Bytes& b) {
    live::Message m;
    return live::decode(b.data(), b.size(), m) == live::Decoded::Ok && m.command == live::kHello &&
           m.nameChars == LiveLink::kNameChars;
}

void test_hello_at_start_then_backs_off_until_heard() {
    FakeHal hal;
    LiveLink link(hal, true, 4);
    link.update(hal.millis());
    TEST_ASSERT_EQUAL(1, hal.sentSysEx.size());
    TEST_ASSERT_TRUE(isHello(hal.sentSysEx[0]));
    std::vector<uint32_t> at;
    for (int ms = 1; ms <= 20000; ++ms) {
        hal.advance(1);
        size_t before = hal.sentSysEx.size();
        link.update(hal.millis());
        if (hal.sentSysEx.size() != before) at.push_back(hal.millis());
    }
    TEST_ASSERT_EQUAL(4, at.size());   // 1, 3, 7 and 15 s; then it stops
    TEST_ASSERT_EQUAL(1000, at[0]);
    TEST_ASSERT_EQUAL(3000, at[1]);
    TEST_ASSERT_EQUAL(7000, at[2]);
    TEST_ASSERT_EQUAL(15000, at[3]);
}

void test_hello_stops_once_the_host_answers() {
    FakeHal hal;
    LiveLink link(hal, true, 4);
    link.update(0);
    hal.injectSysEx(label(0, live::Kind::Title, 0, live::kNoGroup, "FX"));
    for (int ms = 1; ms <= 20000; ++ms) { hal.advance(1); link.update(hal.millis()); }
    TEST_ASSERT_EQUAL(1, hal.sentSysEx.size());
    TEST_ASSERT_TRUE(link.heard());
    TEST_ASSERT_EQUAL_STRING("FX", link.labels().title(0));
}

void test_hello_waits_for_usb_without_counting() {
    FakeHal hal;
    hal.sysexAccept = false;   // not connected yet
    LiveLink link(hal, true, 4);
    for (int ms = 0; ms < 2000; ++ms) { link.update(hal.millis()); hal.advance(1); }
    TEST_ASSERT_EQUAL(0, link.hellosSent());
    hal.sysexAccept = true;
    for (int ms = 0; ms < 150; ++ms) { link.update(hal.millis()); hal.advance(1); }
    TEST_ASSERT_EQUAL(1, hal.sentSysEx.size());   // within 100 ms of USB coming up
}

void test_other_sysex_and_hello_from_elsewhere_are_ignored() {
    FakeHal hal;
    LiveLink link(hal, true, 4);
    hal.injectSysEx(hex("F0 7E 7F 06 01 F7"));
    hal.injectSysEx(hex("F0 7D 44 6E 02 03 F7"));
    uint8_t h[8];
    size_t n = live::encodeHello(h, sizeof h, 10);
    hal.injectSysEx(h, n);
    link.update(0);
    TEST_ASSERT_EQUAL(3, link.ignored());
    TEST_ASSERT_FALSE(link.heard());
}

void test_switched_off_sends_nothing_and_ignores_labels() {
    FakeHal hal;
    LiveLink link(hal, false, 4);
    hal.injectSysEx(label(0, live::Kind::Title, 0, live::kNoGroup, "FX"));
    for (int ms = 0; ms < 5000; ++ms) { link.update(hal.millis()); hal.advance(1); }
    TEST_ASSERT_EQUAL(0, hal.sentSysEx.size());
    TEST_ASSERT_TRUE(hal.incomingSysEx.empty());   // taken from the Hal, then ignored
    TEST_ASSERT_FALSE(link.labels().any());
}

// ---------------------------------------------------------------- through the whole app

// These tests look at display 1, so a temporary "live_display": 1 in the file is set back.
static std::string liveConfig() {
    std::string s = readFile("config.live.json");
    const std::string k = "\"live_display\": 1";
    size_t i = s.find(k);
    if (i != std::string::npos) s[i + k.size() - 1] = '2';
    return s;
}

static void run(FakeHal& hal, App& app, int ms) {
    for (int i = 0; i < ms; ++i) { hal.advance(1); app.loop(); }
}

static void sendFxBank(FakeHal& hal) {
    hal.injectSysEx(label(0, live::Kind::Title, 0, live::kNoGroup, "FX"));
    const char* devs[] = {"Reverb", "Echo", "Glue Cmprs", "Auto Filter Long"};
    for (uint8_t g = 0; g < 4; ++g) hal.injectSysEx(label(0, live::Kind::Group, g, live::kNoGroup, devs[g]));
    hal.injectSysEx(label(0, live::Kind::Control, 5, 1, "Feedback"));
    hal.injectSysEx(value(0, 5, "35 %"));
}

void test_app_hello_then_names_on_display_1() {
    std::string json = liveConfig();
    TEST_ASSERT_FALSE_MESSAGE(json.empty(), "hardware/density-proto/board/config.live.json not found");
    FakeHal hal;
    hal.files["/config.json"] = json;
    App app(hal);
    app.setup();
    run(hal, app, 200);
    TEST_ASSERT_EQUAL(1, hal.sentSysEx.size());
    TEST_ASSERT_TRUE(isHello(hal.sentSysEx[0]));
    // No names yet: display 1 is exactly what it was (Levels next to the Banks page).
    FakeDisplay& d1 = hal.fakeDisplay(1);
    TEST_ASSERT_FALSE(app.ui().liveView().active());

    sendFxBank(hal);
    run(hal, app, 200);
    TEST_ASSERT_TRUE(app.ui().liveView().active());
    TEST_ASSERT_TRUE_MESSAGE(d1.shows("FX"), d1.allText().c_str());
    TEST_ASSERT_TRUE(d1.shows("Reverb"));
    TEST_ASSERT_TRUE(d1.shows("Glue Cmprs"));
    TEST_ASSERT_TRUE(d1.shows("Auto Filter Long"));   // too long for large text: small
    // Ordered top to bottom like the knob rows; large where it fits.
    int yRev = -1, yEcho = -1;
    for (auto& t : d1.textItems) {
        if (t.s == "Reverb") { yRev = t.y; TEST_ASSERT_EQUAL(2, t.size); }
        if (t.s == "Echo") yEcho = t.y;
        if (t.s == "Auto Filter Long") TEST_ASSERT_EQUAL(1, t.size);
    }
    TEST_ASSERT_TRUE(yRev >= 0 && yEcho > yRev);
    // The hello stops once Live has answered.
    run(hal, app, 20000);
    TEST_ASSERT_EQUAL(1, hal.sentSysEx.size());
}

void test_app_moving_a_labelled_knob_shows_its_name_and_value() {
    std::string json = liveConfig();
    TEST_ASSERT_FALSE(json.empty());
    FakeHal hal;
    hal.files["/config.json"] = json;
    hal.setAllAnalog(2000);
    App app(hal);
    app.setup();
    run(hal, app, 100);
    sendFxBank(hal);
    run(hal, app, 100);
    // Turn knob 6 (row 2, column 2): CCs flow as always while the screen shows its name.
    hal.clearSent();
    for (int i = 1; i <= 100; ++i) {
        hal.setAnalog(5, uint16_t(2000 + 10 * i));
        hal.advance(1);
        app.loop();
    }
    run(hal, app, 60);
    FakeDisplay& d1 = hal.fakeDisplay(1);
    TEST_ASSERT_EQUAL(5, app.ui().liveView().shown());
    TEST_ASSERT_TRUE_MESSAGE(d1.shows("Feedback"), d1.allText().c_str());
    TEST_ASSERT_TRUE(d1.shows("35 %"));
    TEST_ASSERT_TRUE(d1.shows("Echo"));   // its row's device, on the top line
    bool cc = false;
    for (auto& m : hal.sent) cc |= m.type == MidiType::CC;
    TEST_ASSERT_TRUE(cc);
    // A new value text from Live while it is on show.
    hal.injectSysEx(value(0, 5, "62 %"));
    run(hal, app, 60);
    TEST_ASSERT_TRUE(d1.shows("62 %"));
    // Back to the names once it has been still for a while.
    run(hal, app, 300 + LiveView::kHoldMs + 100);
    TEST_ASSERT_EQUAL(kNone, app.ui().liveView().shown());
    TEST_ASSERT_TRUE(d1.shows("Reverb"));
    TEST_ASSERT_FALSE(d1.shows("Feedback"));
}

void test_app_unlabelled_bank_behaves_as_before() {
    std::string json = liveConfig();
    FakeHal hal;
    hal.files["/config.json"] = json;
    App app(hal);
    app.setup();
    run(hal, app, 100);
    sendFxBank(hal);   // names for bank 1 only
    run(hal, app, 100);
    app.engine().setBank(3);
    run(hal, app, 200);
    TEST_ASSERT_FALSE(app.ui().liveView().active());
    TEST_ASSERT_FALSE(hal.fakeDisplay(1).shows("Reverb"));
}

void test_app_live_labels_false() {
    FakeHal hal;
    hal.files["/config.json"] = "{\"name\":\"No names\",\"live_labels\":false}";
    App app(hal);
    app.setup();
    TEST_ASSERT_TRUE(app.message().empty());
    sendFxBank(hal);
    run(hal, app, 3000);
    TEST_ASSERT_EQUAL(0, hal.sentSysEx.size());
    TEST_ASSERT_FALSE(app.ui().liveView().active());
    TEST_ASSERT_FALSE(hal.fakeDisplay(1).shows("Reverb"));
}

// A burst of names while a knob moves: every CC still goes out (the engine reads channel MIDI
// first, and SysEx never stands in its way).
void test_app_burst_of_labels_while_knob_moves() {
    std::string json = liveConfig();
    FakeHal hal;
    hal.files["/config.json"] = json;
    hal.setAllAnalog(100);
    App app(hal);
    app.setup();
    run(hal, app, 100);
    for (int rep = 0; rep < 3; ++rep)
        for (uint8_t b = 0; b < 4; ++b)
            for (uint8_t a = 0; a < 19; ++a) {
                hal.injectSysEx(label(b, live::Kind::Control, a, uint8_t(a / 4), "Param name 12"));
                hal.injectSysEx(value(b, a, "-12.0 dB"));
            }
    hal.clearSent();
    for (int i = 1; i <= 400; ++i) {
        hal.setAnalog(0, uint16_t(std::min(4095, 100 + 10 * i)));
        hal.advance(1);
        app.loop();
    }
    run(hal, app, 100);
    TEST_ASSERT_TRUE(hal.incomingSysEx.empty());
    TEST_ASSERT_EQUAL_STRING("Param name 12", app.live().labels().control(3, 18));
    const MidiMsg* last = nullptr;
    for (auto& m : hal.sent) if (m.type == MidiType::CC && m.number == 16) last = &m;
    TEST_ASSERT_NOT_NULL(last);
    TEST_ASSERT_TRUE(last->value >= 120);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_sysex_whole_message);
    RUN_TEST(test_sysex_split_across_packets_and_channel_bytes_outside);
    RUN_TEST(test_sysex_realtime_bytes_inside_are_ignored);
    RUN_TEST(test_sysex_oversize_dropped_then_next_ok);
    RUN_TEST(test_sysex_truncated_by_status_or_new_start);
    RUN_TEST(test_sysex_ring_holds_and_refuses_when_full);
    RUN_TEST(test_protocol_matches_shared_examples);
    RUN_TEST(test_protocol_longest_message_fits);
    RUN_TEST(test_store_sets_reads_and_clears);
    RUN_TEST(test_store_ignores_what_the_board_does_not_have);
    RUN_TEST(test_store_size_in_ram);
    RUN_TEST(test_hello_at_start_then_backs_off_until_heard);
    RUN_TEST(test_hello_stops_once_the_host_answers);
    RUN_TEST(test_hello_waits_for_usb_without_counting);
    RUN_TEST(test_other_sysex_and_hello_from_elsewhere_are_ignored);
    RUN_TEST(test_switched_off_sends_nothing_and_ignores_labels);
    RUN_TEST(test_app_hello_then_names_on_display_1);
    RUN_TEST(test_app_moving_a_labelled_knob_shows_its_name_and_value);
    RUN_TEST(test_app_unlabelled_bank_behaves_as_before);
    RUN_TEST(test_app_live_labels_false);
    RUN_TEST(test_app_burst_of_labels_while_knob_moves);
    return UNITY_END();
}
