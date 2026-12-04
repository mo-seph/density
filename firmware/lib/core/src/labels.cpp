#include "labels.h"
#include <cstring>

namespace density {

void LabelStore::init(uint8_t numBanks, uint8_t numAnalog, uint8_t numPads) {
    nb_ = numBanks < kMaxBanks ? numBanks : kMaxBanks;
    na_ = numAnalog < kMaxAnalog ? numAnalog : kMaxAnalog;
    np_ = numPads < kMaxPads ? numPads : kMaxPads;
    perBank_ = static_cast<uint16_t>(1 + kGroups + 2 * na_ + np_);
    const size_t slots = size_t(nb_) * perBank_;
    text_.reset(slots ? new char[slots * kSlot] : nullptr);
    const size_t links = size_t(nb_) * (na_ + np_);
    groupOf_.reset(links ? new uint8_t[links] : nullptr);
    names_.reset(nb_ ? new uint16_t[nb_] : nullptr);
    clear();
    changes_ = 0;
}

void LabelStore::clear() {
    const size_t slots = size_t(nb_) * perBank_;
    if (text_) memset(text_.get(), 0, slots * kSlot);
    if (groupOf_) memset(groupOf_.get(), kNone, size_t(nb_) * (na_ + np_));
    for (uint8_t b = 0; b < nb_; ++b) names_[b] = 0;
    ++changes_;
}

bool LabelStore::any() const {
    for (uint8_t b = 0; b < nb_; ++b)
        if (names_[b]) return true;
    return false;
}

size_t LabelStore::bytes() const {
    return size_t(nb_) * perBank_ * kSlot + size_t(nb_) * (na_ + np_) + size_t(nb_) * sizeof(uint16_t);
}

uint8_t LabelStore::controlGroup(BankId b, AnalogId a) const {
    if (b >= nb_ || a >= na_ || !groupOf_) return kNone;
    return groupOf_[size_t(b) * (na_ + np_) + a];
}

uint8_t LabelStore::padGroup(BankId b, PadId p) const {
    if (b >= nb_ || p >= np_ || !groupOf_) return kNone;
    return groupOf_[size_t(b) * (na_ + np_) + na_ + p];
}

bool LabelStore::put(BankId b, uint16_t slot, const char* s, bool isName) {
    char* d = slotPtr(b, slot);
    if (strncmp(d, s, kSlot) == 0) return false;
    const bool wasSet = d[0] != 0, nowSet = s[0] != 0;
    size_t n = strlen(s);
    if (n > live::kMaxText) n = live::kMaxText;
    memcpy(d, s, n);
    d[n] = 0;
    if (isName && wasSet != nowSet) {
        if (nowSet) ++names_[b];
        else --names_[b];
    }
    ++changes_;
    return true;
}

bool LabelStore::apply(const live::Message& m) {
    if (m.command == live::kClear) {
        clear();
        return true;
    }
    if (!text_ || m.bank >= nb_) return false;
    const BankId b = m.bank;
    if (m.command == live::kValue) {
        if (m.index >= na_) return false;
        return put(b, static_cast<uint16_t>(1 + kGroups + na_ + np_ + m.index), m.text, false);
    }
    if (m.command != live::kLabel) return false;
    const uint8_t g = m.group == live::kNoGroup ? kNone : m.group;
    switch (m.kind) {
        case live::Kind::Title:
            return put(b, 0, m.text, true);
        case live::Kind::Group:
            if (m.index >= kGroups) return false;
            return put(b, static_cast<uint16_t>(1 + m.index), m.text, true);
        case live::Kind::Control: {
            if (m.index >= na_) return false;
            uint8_t& link = groupOf_[size_t(b) * (na_ + np_) + m.index];
            const bool linkChanged = link != g;
            link = g;
            if (linkChanged) ++changes_;
            return put(b, static_cast<uint16_t>(1 + kGroups + m.index), m.text, true) || linkChanged;
        }
        case live::Kind::Pad: {
            if (m.index >= np_) return false;
            uint8_t& link = groupOf_[size_t(b) * (na_ + np_) + na_ + m.index];
            const bool linkChanged = link != g;
            link = g;
            if (linkChanged) ++changes_;
            return put(b, static_cast<uint16_t>(1 + kGroups + na_ + m.index), m.text, true) || linkChanged;
        }
    }
    return false;
}

}  // namespace density
