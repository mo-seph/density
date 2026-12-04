// A board as the core sees it, without pins: counts, which pad sits under which analog
// control, and how many pads have a light. One header per board (density_proto.h, and
// density_large_b3.h, generated from the in-development Large B3 KiCad project).
// Used by the board drivers in src/board/ and by the browser build (web/wasm), so the
// numbers live in one place. Pins and chain orders stay in the driver's own table.
#pragma once
#include <cstdint>
#include <cstring>
#include "density/hal.h"

namespace density {
namespace boards {

struct BoardDesc {
    const char* id;          // HardwareInfo::name, e.g. "density_proto"
    const char* title;       // for people
    uint8_t numKnobs, numFaders, numPedals;
    uint8_t numPads;
    uint8_t numLitPads;      // pads 0..numLitPads-1 have an LED; the rest are plain buttons
    uint8_t numEncoders, numDisplays;
    const uint8_t* padUnder; // numKnobs + numFaders + numPedals entries: pad id or kNone

    constexpr uint8_t numAnalog() const { return numKnobs + numFaders + numPedals; }
    constexpr bool fitsCore() const {
        return numAnalog() <= kMaxAnalog && numPads <= kMaxPads && numLitPads <= numPads &&
               numEncoders <= kMaxEncoders && numDisplays <= kMaxDisplays;
    }
};

// The HardwareInfo the core gets. `name` defaults to the board id.
inline HardwareInfo makeHardwareInfo(const BoardDesc& d, const char* name = nullptr) {
    HardwareInfo hw;
    hw.name = name ? name : d.id;
    hw.numKnobs = d.numKnobs;
    hw.numFaders = d.numFaders;
    hw.numPedals = d.numPedals;
    hw.numPads = d.numPads;
    hw.numLitPads = d.numLitPads;
    hw.numEncoders = d.numEncoders;
    hw.numDisplays = d.numDisplays;
    for (uint8_t a = 0; a < d.numAnalog() && a < kMaxAnalog; ++a) hw.padUnder[a] = d.padUnder[a];
    return hw;
}

}  // namespace boards
}  // namespace density
