// Every board the firmware knows, by id (HardwareInfo::name).
#pragma once
#include "boards/density_proto.h"
#include "boards/density_large_b3.h"

namespace density {
namespace boards {

inline constexpr const BoardDesc* kAll[] = {&kProto, &kLargeB3};

static_assert(kProto.fitsCore(), "prototype exceeds the core's limits (types.h)");
static_assert(kLargeB3.fitsCore(), "Large B3 exceeds the core's limits (types.h)");

// nullptr if unknown.
inline const BoardDesc* find(const char* id) {
    if (!id) return nullptr;
    for (const BoardDesc* d : kAll)
        if (std::strcmp(d->id, id) == 0) return d;
    return nullptr;
}

}  // namespace boards
}  // namespace density
