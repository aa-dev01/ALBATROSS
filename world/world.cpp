#include "world.hpp"
#include "environment.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace albatross {
World::World(uint64_t seed, Drive drive, int frontMetres, bool legacyTernWing)
    : physics_(dt, drive==Drive::tern ? Dynamics::Model::tern :
                   drive==Drive::piston ? Dynamics::Model::pistonCub : Dynamics::Model::electricCub), seed_(seed), frontMetres_(frontMetres),
      legacyTernWing_(legacyTernWing) {
    if (legacyTernWing && drive!=Drive::tern) throw std::invalid_argument("Invalid legacy wing model");
    if (frontMetres < -24 || frontMetres > 24 || frontMetres%6)
        throw std::invalid_argument("Invalid gust front offset");
    frame_.power.start(drive);
    frame_.power.rpm = physics_.rpm();
    frame_.power.evaluationRpm = frame_.power.rpm;
    frame_.truth = physics_.truth();
    frame_.instruments = physics_.instruments();
    frame_.clearance_m = frame_.truth.agl_m;
    frame_.applied.throttle = drive==Drive::tern ? .3 : spawn_throttle;
    probe_ = frame_.truth.airspeed_mps;
    origin_.truth = probe_;
    frame_.origin = origin_;
    frame_.air = {probe_, 0, true};
    pipeline_.fill({frame_.air, origin_});
}

// SplitMix64 output transform on disjoint tick/channel counters. Toggling one
// fault never changes the random numbers used by any other instrument.
double World::random(uint64_t channel) const {
    uint64_t z = seed_ + (frame_.tick * 8 + channel) * 0x9e3779b97f4a7c15ULL;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    z ^= z >> 31;
    return static_cast<double>(z >> 11) * 0x1p-52 - 1.0;
}

const Frame& World::advance(Input in) {
    auto u = in.command;
    for (double v : {u.pitch, u.roll, u.yaw, u.throttle}) {
        if (!(v >= -1 && v <= 1)) throw std::invalid_argument("Invalid command");
    }
    if (u.throttle < 0 || in.hazards >= (frame_.power.tern ? 2*motorEnable : missRight)) throw std::invalid_argument("Invalid input");
    const auto on = [&](unsigned bit) { return (in.hazards & bit) != 0; };
    auto& f = frame_;
    const bool update = f.tick>0 && f.tick%4==0;
    if (on(missRight) && !update) throw std::invalid_argument("No right pulse on this tick");
    ++f.tick;
    // Uncalibrated bench loads. No orientation, altitude or rate feedback.
    auto move = [](double& pos, double target, double rate) {
        pos += std::clamp(target - pos, -rate * dt, rate * dt);
    };
    if (f.power.tern) {
        // The airborne fixture has its first falling edges at 20 ms.
        const int64_t end=f.tick*5000;
        outputs_.until(end-5000);
        const double channels[]{u.pitch,u.roll,u.roll,u.yaw,u.throttle};
        if (update) for (unsigned i=0;i<5;++i) {
            const int width = i==4 ? 1000+std::lround(1000*channels[i]) :
                                    1500+std::lround(500*channels[i]);
            if (i!=2 || !on(missRight)) outputs_.pulse(i,width);
        }
        if (on(motorEnable)) outputs_.enable();
        outputs_.until(end,false,on(jam),on(slow));
        const auto& servos=outputs_.actual();
        f.left=servos.position(1);
        f.right=servos.position(2);
        f.applied=servos.controls();
    } else {
        move(f.applied.pitch, u.pitch, 3.0);
        if (!on(jam)) move(f.applied.roll, u.roll, on(slow) ? 0.18 : 3.0);
        move(f.applied.yaw, u.yaw, 2.5);
        move(f.applied.throttle, u.throttle, 1.25);
    }
    if (on(gust)) {
        // Filtered uniform disturbances in NED. Spatially uniform across the wing.
        gusts_.north_mps = 0.985 * gusts_.north_mps + 0.45 * random(1);
        gusts_.east_mps = 0.985 * gusts_.east_mps + 0.45 * random(2);
        gusts_.down_mps = 0.985 * gusts_.down_mps + 0.22 * random(3);
    } else {
        gusts_ = {};
    }
    const auto x = berlin::east(f.truth), y = berlin::north(f.truth);
    f.airspace = {seed_,in.hazards,(f.tick-1)*dt,frontMetres_};
    f.cell = {};
    f.wind = f.airspace.sample(x,y,f.truth.altitude_m,&f.cell,gusts_);
    f.wing = on(spatial|gradient) ? sampleWing(f.airspace,f.truth,physics_.spanMetres()) : Wing{};
    if (f.terrain != on(relief))
        physics_.setGround(on(relief) ? berlin::ground(x,y) : berlin::datum);
    f.terrain = on(relief);
    auto physical = f.applied;
    if (f.power.electric) physical.throttle = f.power.supply(physical.throttle);
    f.truth = physics_.step(physical, f.wind, on(gradient) && !legacyTernWing_ ? f.wing.roll : 0.);
    if (f.power.tern) {
        auto& p = f.power;
        p.evaluationRpm = p.rpm;
        p.advanceRatio = physics_.advanceRatio();
        p.propLoadW = physics_.propellerLoadWatts();
        p.density = physics_.densityKgM3();
        if (!(p.density>0 && std::isfinite(p.density))) throw std::runtime_error("Invalid air density");
        for (double v : {p.advanceRatio,p.propLoadW,physics_.rpm(),physics_.thrustN()})
            if (!std::isfinite(v)) throw std::runtime_error("Non-finite Tern propeller state");
        if (!p.firstOutside && p.outsidePropTable()) p.firstOutside = f.tick;
    }
    f.aero = physics_.aerodynamics();
    f.instruments = physics_.instruments();
    f.power.rpm = physics_.rpm();
    f.power.thrust_n = physics_.thrustN();
    if (f.power.electric && !(std::abs(physics_.motorWatts()-f.power.shaft_w) < .001))
        throw std::runtime_error("Motor and battery power disagree");
    if (f.terrain) {
        // The last endpoint is the ground for the next integration. Query
        // AGL again after moving, without advancing the equations twice.
        const auto e = berlin::east(f.truth), n = berlin::north(f.truth);
        physics_.setGround(berlin::ground(e,n));
        f.truth = physics_.truth();
        f.clearance_m = f.truth.altitude_m - berlin::surface(e,n);
    } else {
        f.clearance_m = f.truth.agl_m;
    }
    f.bias = on(drift) ? f.bias + 0.008 * random(4) : 0;
    if (!on(freeze)) {
        origin_ = {f.tick, f.truth.airspeed_mps, f.bias, on(noise) ? 0.45 * random(5) : 0};
        probe_ = std::max(0., origin_.truth + origin_.bias + origin_.noise);
    }
    // A frozen transducer can keep delivering fresh, valid packets.
    pipeline_[f.tick % pipeline_.size()] = {{probe_, f.tick, true}, origin_};
    const auto& delivered = pipeline_[(f.tick + (on(delay) ? 1 : 0)) % pipeline_.size()];
    f.air = delivered.packet;
    f.origin = delivered.origin;
    if (on(dropout) && random(6) < -0.8) f.air.valid = false;
    return f;
}
} // namespace albatross
