#include "world.hpp"
#include <algorithm>
#include <bit>
#include <cmath>

namespace albatross {
namespace {
constexpr double capacity = 36 * 3600.; // coulombs
constexpr double resistance = .13, efficiency = .91;
double openVoltage(double soc) { return 285 + 100*soc; }
double smooth(double t) {
    t = std::clamp(t,0.,1.);
    return t*t*(3-2*t);
}
}

void Power::start(Drive drive) {
    electric = drive != Drive::piston;
    if (!electric) return;
    charge = drive == Drive::reserve ? .043 : 1.;
    tern = drive==Drive::tern;
    volts = tern ? TERN_nominal_v : openVoltage(charge);
}

double Power::supply(double throttle) {
    if (tern) {
        constexpr double packWh = TERN_nominal_v*TERN_capacity_ah;
        const double available = charge*packWh*3600/dt;
        const double demand = throttle*TERN_motor_w/TERN_efficiency+TERN_hotel_w;
        const double drawn = std::min(demand,available);
        if (drawn<demand) throttle=std::max(0.,drawn-TERN_hotel_w)*TERN_efficiency/TERN_motor_w;
        shaft_w=throttle*TERN_motor_w;
        loss_w=drawn-shaft_w;
        amps=drawn/volts;
        used_wh+=drawn*dt/3600;
        charge=drawn>=available ? 0. : std::max(0.,1-used_wh/packWh);
        return throttle;
    }
    // Solve P = I(Voc - IR) on the low-current branch. Bound the last
    // partial step by the remaining charge, then let the prop windmill.
    const double voc = openVoltage(charge);
    const double demand = rating*throttle/efficiency;
    const double requested = 2*demand/(voc+std::sqrt(voc*voc-4*resistance*demand));
    const double limit = charge*capacity/dt;
    amps = std::min({155., requested, limit});
    volts = voc - amps*resistance;
    shaft_w = std::min(rating, volts*amps*efficiency);
    loss_w = voc*amps - shaft_w;
    used_wh += voc*amps*dt/3600;
    charge = amps >= limit ? 0. : charge - amps*dt/capacity;
    return shaft_w/rating;
}

Cell stormAt(double east, double north, double altitude, double seconds, uint64_t seed) {
    // Eastward travelling elliptical shower. The renderer uses the same
    // centre, horizontal radii and cloud deck in scene coordinates.
    Cell cell;
    cell.active = true;
    // Two signed offsets from the reference track. The same seed gives
    // the same path even after the pilot switches the cell off and on.
    const uint64_t key = (seed ^ demoSeed) * 0x9e3779b97f4a7c15ULL;
    auto offset = [](uint32_t bits) {
        return std::bit_cast<int32_t>(bits) * 0x1p-31;
    };
    cell.east = -650 + 180*offset(key >> 32) + 12*seconds;
    cell.north = -150 + 140*offset(key) + 2*seconds;
    const double u = (east-cell.east)/540, v = (north-cell.north)/440;
    const double radius = std::hypot(u,v);
    const double z = altitude - 50;
    cell.cloud = smooth((1.22-radius)/.5)*smooth((z-165)/120)*smooth((1100-z)/360);
    cell.rain = smooth((1.07-radius)/.64)*smooth((810-z)/460);
    const double wave = std::sin(12*u+4*v+seconds*.8)*std::cos(6*v-seconds*.44);
    const double outflow = 4*cell.rain*smooth(z/40);
    // Downburst near the core and ascent along the leading edge, in NED.
    cell.wind = {outflow*(v-.32*wave), outflow*(u+.3*wave),
                 smooth(z/40)*(cell.rain*(3.4+1.3*wave)-2.4*cell.cloud)};
    for (double strike : lightningTimes) {
        for (double lag : {0., .14}) {
            double elapsed = seconds-strike-lag;
            if (elapsed >= 0 && elapsed < .48)
                cell.flash += std::exp(-elapsed*18)*(lag == 0 ? 1. : .45);
        }
    }
    return cell;
}
} // namespace albatross
