#pragma once
#include <albatross/dynamics.hpp>
#include <algorithm>
#include <array>

namespace albatross {
// Airborne test fixture. Units of 1e-8 normalized travel give integer
// rates per microsecond. The right servo is mounted in mirror image.
class TernActuators {
    std::array<int,5> actual{0,0,0,0,30000000}, target = actual;
    static constexpr std::array<int,5> rates{300,300,300,250,125};
    static constexpr double scale = 1e8;
public:
    void motorOff() { actual[4]=target[4]=0; }
    // Elevator, left, right, rudder, ESC. Zero width holds the existing target.
    void advance(unsigned i,int offset_us,int width_us,bool stuck=false,bool slow=false,int duration_us=5000) {
        auto travel = [&](int us) {
            if (stuck) return;
            // Slow applies only to the 300-unit ailerons. At odd rates
            // (ESC 125), halving per segment would lose half a unit on
            // odd microseconds. Carry the remainder before extending slow.
            const int limit = us*rates[i]/(slow ? 2 : 1);
            actual[i] += std::clamp(target[i]-actual[i],-limit,limit);
        };
        travel(offset_us);
        if (width_us) target[i] = i==4 ? (width_us-1000)*100000 : (width_us-1500)*200000;
        travel(duration_us-offset_us);
    }
    double position(unsigned i) const { return actual[i]/scale; }
    Controls controls() const {
        return {position(0),(actual[1]+actual[2])/(2*scale),position(3),position(4)};
    }
};
}
