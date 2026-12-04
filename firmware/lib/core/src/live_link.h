// The controller's side of the Live labels protocol (LIVE_SYSEX.md): takes the SysEx the
// host sends (Hal::midiReceiveSysEx) into a LabelStore, and says HELLO so the host sends
// everything again after a reboot or a replug.
//
// HELLO goes out on the first loop pass after start-up (that is, after a config has been
// loaded), then again 1, 3, 7 and 15 s after the previous one, until any message of ours
// arrives from the host; a send the Hal refuses (USB not connected yet) is retried every
// 100 ms without counting. With the config's "live_labels": false it sends nothing and
// ignores what arrives (but still empties the Hal's queue).
#pragma once
#include "density/hal.h"
#include "labels.h"

namespace density {

class LiveLink {
public:
    static constexpr uint8_t kNameChars = 10;      // fits a size-2 line on a 128-pixel display
    static constexpr uint8_t kHelloSends = 5;
    static constexpr uint32_t kHelloFirstGapMs = 1000;   // doubles after each send
    static constexpr uint32_t kRetryMs = 100;      // when the Hal could not send
    static constexpr int kMaxPerUpdate = 16;       // SysEx messages taken per loop pass

    LiveLink(Hal& hal, bool enabled, uint8_t numBanks);

    void update(uint32_t nowMs);

    bool enabled() const { return enabled_; }
    const LabelStore& labels() const { return store_; }
    LabelStore& labels() { return store_; }

    // Since start-up.
    bool heard() const { return heard_; }          // a valid message of ours has arrived
    uint32_t hellosSent() const { return hellos_; }
    uint32_t received() const { return received_; }   // ours, applied (or no change)
    uint32_t ignored() const { return ignored_; }     // not ours, other version, malformed

private:
    void handle(const uint8_t* d, size_t n);

    Hal& hal_;
    bool enabled_;
    LabelStore store_;
    bool heard_ = false;
    bool started_ = false;
    uint32_t nextHelloMs_ = 0;
    uint32_t hellos_ = 0, received_ = 0, ignored_ = 0;
};

}  // namespace density
