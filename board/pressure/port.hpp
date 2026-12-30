#pragma once
#include <cstdint>

namespace albatross::pressure {
// Host-only extension. No timing, acquisition labels or fault controls on the wire.
inline constexpr char port_id[] = "albatross.pressure.conversion/2";
struct Port {
    bool (*publish)(void*,int64_t code);
    bool (*fault)(void*,bool silent,uint64_t hold_ps);
};
}
