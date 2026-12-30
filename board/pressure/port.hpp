#pragma once
#include <cstdint>

namespace albatross::pressure {
// Host-only extension. No timing, acquisition labels or fault controls on the wire.
inline constexpr char port_id[] = "albatross.pressure.conversion/1";
struct Port {
    bool (*publish)(void*,int code);
    bool (*fault)(void*,bool silent,uint64_t hold_ps);
};
}
