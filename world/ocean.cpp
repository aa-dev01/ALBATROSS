#include "world.hpp"
#include "environment.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace albatross {
std::array<Column,4> Atmosphere::columns() const {
    const double phase = double(((seed^demoSeed)*0x9e3779b97f4a7c15ULL)>>11)*0x1p-53*2*std::numbers::pi;
    const double x = 3.8*time + 55*std::sin(phase), y = 1.1*time + 44*std::sin(2*phase);
    return {{{x-186,y+18,44,3.8},{x-386,y-132,68,4.2},
             {x-124,y-330,58,3.6},{x+126,y-25,76,2.9}}};
}

Wind Atmosphere::sample(double east, double north, double altitude, Cell* cell, Wind w) const {
    auto add = [&](Wind v) {
        w.north_mps+=v.north_mps;
        w.east_mps+=v.east_mps;
        w.down_mps+=v.down_mps;
    };
    if (mask & weather) add(berlin::field(east,north,altitude,time,seed,mask & relief));
    if (mask & storm) {
        auto shower=stormAt(east,north,altitude,time,seed);
        if (cell) *cell=shower;
        add(shower.wind);
    }
    if (!(mask & (thermals|front))) return w;
    const double h=altitude-((mask & relief)?berlin::ground(east,north):berlin::datum);
    if (h<=0 || h>=760) return w;
    const double k=std::numbers::pi/760;
    const double envelope=std::sin(k*h)*std::sin(k*h);
    auto sources=columns();
    if (mask & thermals) {
        for (auto [x,y,radius,peak]:sources) {
            // Column with zero net vertical flux over a horizontal plane.
            // Radial inflow below mid-height and outflow above it.
            const double dx=east-x, dy=north-y;
            const double q=(dx*dx+dy*dy)/(radius*radius);
            if (q>36) continue;
            const double g=peak*std::exp(-q);
            const double radial=-.5*g*k*std::sin(2*k*h);
            const double spin=.32*g*envelope/radius;
            add({dy*radial+dx*spin, dx*radial-dy*spin, -g*envelope*(1-q)});
        }
    }
    if (mask & front) {
        // An oblique, travelling ribbon of lift and a broader return flow.
        const double x=east-sources[0].east-82, y=north-sources[0].north+18;
        const double normal=.8*x-.6*y-frontMetres, along=.6*x+.8*y;
        const double a=normal/8., b=along/165.;
        const double strength=envelope*std::exp(-b*b);
        const double core=std::exp(-a*a);
        const double tail=(a+2.)/2.;
        const double up=3.1*strength*(core-.5*std::exp(-tail*tail));
        add({-.72*strength*core,.96*strength*core,-up});
    }
    return w;
}

double Wing::fit(double span) const {
    // Least-squares slope of body-down velocity vs signed rightward
    // distance. Pairing stations cancels uniform flow exactly.
    double sum=0;
    for (int i=1;i<=4;++i) sum+=i*(up[4-i]-up[4+i]);
    return sum/(60*(span/8));
}

Wing sampleWing(const Atmosphere& field, const Truth& t,double span) {
    double cr=std::cos(t.roll_rad), sr=std::sin(t.roll_rad);
    double cp=std::cos(t.pitch_rad), sp=std::sin(t.pitch_rad);
    double cy=std::cos(t.heading_rad), sy=std::sin(t.heading_rad);
    // Columns of body-to-NED for the lateral and downward axes.
    const Wind right{cy*sp*sr-sy*cr, sy*sp*sr+cy*cr, cp*sr};
    const Wind down{cy*sp*cr+sy*sr, sy*sp*cr-cy*sr, cp*cr};
    Wing wing;
    for (int i=-4;i<=4;++i) {
        const double y=i*span/8;
        auto air=field.sample(berlin::east(t)+y*right.east_mps,berlin::north(t)+y*right.north_mps,
                              t.altitude_m-y*right.down_mps);
        wing.up[i+4]=-(down.north_mps*air.north_mps + down.east_mps*air.east_mps +
                       down.down_mps*air.down_mps);
    }
    wing.roll=wing.fit(span);
    return wing;
}
} // namespace albatross
