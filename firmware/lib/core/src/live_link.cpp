#include "live_link.h"
#include "live_protocol.h"

namespace density {

LiveLink::LiveLink(Hal& hal, bool enabled, uint8_t numBanks) : hal_(hal), enabled_(enabled) {
    if (enabled_) {
        const HardwareInfo& hw = hal.info();
        store_.init(numBanks, hw.numAnalog(), hw.numPads);
    }
}

void LiveLink::handle(const uint8_t* d, size_t n) {
    live::Message m;
    if (live::decode(d, n, m) != live::Decoded::Ok) {
        ++ignored_;
        return;
    }
    if (m.command == live::kHello) {   // only a controller says hello: not for us
        ++ignored_;
        return;
    }
    heard_ = true;
    ++received_;
    store_.apply(m);
}

void LiveLink::update(uint32_t nowMs) {
    uint8_t buf[kMaxSysEx];
    for (int i = 0; i < kMaxPerUpdate; ++i) {
        const size_t n = hal_.midiReceiveSysEx(buf, sizeof buf);
        if (!n) break;
        if (enabled_) handle(buf, n);
    }
    if (!enabled_ || heard_ || hellos_ >= kHelloSends) return;
    if (!started_) {
        started_ = true;
        nextHelloMs_ = nowMs;
    }
    if (static_cast<int32_t>(nowMs - nextHelloMs_) < 0) return;
    uint8_t hello[8];
    const size_t n = live::encodeHello(hello, sizeof hello, kNameChars);
    if (n && hal_.midiSendSysEx(hello, n)) {
        nextHelloMs_ = nowMs + (kHelloFirstGapMs << hellos_);
        ++hellos_;
    } else {
        nextHelloMs_ = nowMs + kRetryMs;
    }
}

}  // namespace density
