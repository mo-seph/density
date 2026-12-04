// Names and value texts sent by the host (the Live script) over SysEx, per bank: the bank's
// title, its groups ("units": one device or track per row of knobs), each analog control's
// and pad's name and group, and each analog control's value as the host displays it.
// See LIVE_SYSEX.md and live_protocol.h.
//
// One block of fixed-size slots, allocated once by init() at start-up and never resized, so
// nothing is allocated in the loop. Every text is at most live::kMaxText characters.
// Size: numBanks x (1 + kGroups + 2 x numAnalog + numPads) x 17 bytes, plus one byte per
// control and pad per bank for its group (bytes() gives the figure).
#pragma once
#include "density/types.h"
#include "live_protocol.h"
#include <cstddef>
#include <cstdint>
#include <memory>

namespace density {

class LabelStore {
public:
    static constexpr uint8_t kGroups = 8;                  // groups kept per bank
    static constexpr size_t kSlot = live::kMaxText + 1;

    // Allocate for this many banks, analog controls and pads (all clamped to the core's
    // maximums). Call once, at start-up. Everything starts empty.
    void init(uint8_t numBanks, uint8_t numAnalog, uint8_t numPads);

    // Apply a decoded LABEL, VALUE or CLEAR. False if it changed nothing (out of range for
    // this board, another command, or the same text again).
    bool apply(const live::Message& m);
    void clear();

    // "" when there is no such label.
    const char* title(BankId b) const { return at(b, 0); }
    const char* group(BankId b, uint8_t g) const { return g < kGroups ? at(b, 1 + g) : ""; }
    const char* control(BankId b, AnalogId a) const { return a < na_ ? at(b, 1 + kGroups + a) : ""; }
    const char* pad(BankId b, PadId p) const { return p < np_ ? at(b, 1 + kGroups + na_ + p) : ""; }
    const char* value(BankId b, AnalogId a) const { return a < na_ ? at(b, 1 + kGroups + na_ + np_ + a) : ""; }
    // The group a control or pad belongs to, kNone if the host did not say.
    uint8_t controlGroup(BankId b, AnalogId a) const;
    uint8_t padGroup(BankId b, PadId p) const;

    // True if bank b has any name at all (title, group, control or pad; values do not count).
    bool hasNames(BankId b) const { return b < nb_ && names_[b] > 0; }
    bool any() const;
    uint8_t banks() const { return nb_; }

    size_t bytes() const;            // RAM held by the store's buffers
    uint32_t changes() const { return changes_; }   // counts every change, for tests

private:
    const char* at(BankId b, uint16_t slot) const {
        return (b < nb_ && text_) ? &text_[(size_t(b) * perBank_ + slot) * kSlot] : "";
    }
    char* slotPtr(BankId b, uint16_t slot) { return &text_[(size_t(b) * perBank_ + slot) * kSlot]; }
    bool put(BankId b, uint16_t slot, const char* s, bool isName);

    uint8_t nb_ = 0, na_ = 0, np_ = 0;
    uint16_t perBank_ = 0;   // slots per bank
    std::unique_ptr<char[]> text_;
    std::unique_ptr<uint8_t[]> groupOf_;    // [bank][control..., pad...]
    std::unique_ptr<uint16_t[]> names_;     // non-empty names per bank
    uint32_t changes_ = 0;
};

}  // namespace density
