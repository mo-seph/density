// The 125 x 130 mm prototype (density_proto) as the core sees it. Pins, shift-register bits
// and the LED chain order are in src/board/density_proto/board_table.h.
#pragma once
#include "boards/board_desc.h"

namespace density {
namespace boards {

// Knob i (AnalogId 0-15) sits over pad i; the fader (16) and pedals (17, 18) have none.
inline constexpr uint8_t kProtoPadUnder[19] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, kNone, kNone, kNone,
};

inline constexpr BoardDesc kProto = {
    "density_proto", "Density prototype 125 x 130",
    /*knobs*/ 16, /*faders*/ 1, /*pedals*/ 2,
    /*pads*/ 20, /*litPads*/ 20,
    /*encoders*/ 1, /*displays*/ 2,
    kProtoPadUnder,
};

}  // namespace boards
}  // namespace density
