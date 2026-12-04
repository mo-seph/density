// Generated from the Large B3 KiCad project, which is in development and not yet published, so
// this file is maintained as a checked-in file for now. Keep it in step with web/boards/large_b3.json.
// Density Large B3 (308 x 204 mm): what the core needs to know about it, without pins.
// Numbering (config selectors knobN / faderN / padN, 1-based) is in density_large_b3.md.
#pragma once
#include "boards/board_desc.h"

namespace density {
namespace boards {

// padUnder[analog id] = pad id (0-based) paired with that control, kNone if none. 43 entries:
// knobs 0-27, faders 28-40, pedals 41-42.
inline constexpr uint8_t kLargeB3PadUnder[43] = {
    0, 1, 2, 3, 4, 5, 6, 7,
    kNone, kNone, kNone, kNone, 64, 65, 66, 67,
    68, 69, 70, 71, 72, 73, 74, 75,
    76, 77, 78, 79, kNone, kNone, kNone, kNone,
    kNone, kNone, kNone, kNone, kNone, kNone, kNone, kNone,
    kNone, kNone, kNone,
};

inline constexpr BoardDesc kLargeB3 = {
    "density_large_b3", "Density Large B3",
    /*knobs*/ 28, /*faders*/ 13, /*pedals*/ 2,
    /*pads*/ 115, /*litPads*/ 108,   // pads 109-115 are buttons without a light
    /*encoders*/ 5, /*displays*/ 4,
    kLargeB3PadUnder,
};

}  // namespace boards
}  // namespace density
