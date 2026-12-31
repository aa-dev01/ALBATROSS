#pragma once
#include <albatross/tern_outputs.hpp>
#include <array>
#include <cstdint>
#include <string_view>

namespace albatross {
constexpr unsigned hz = 200;
constexpr double dt = 1.0 / hz;
constexpr uint64_t demoSeed = 26061948;
constexpr std::array lightningTimes{8.4, 17.1, 26.6, 43.25, 55.8};

enum Hazard : unsigned {
    gust = 1, noise = 2, drift = 4, delay = 8, dropout = 16, freeze = 32,
    slow = 64, jam = 128, relief = 256, weather = 512, storm = 1024,
    thermals = 2048, front = 4096, gradient = 8192, missRight = 16384, motorEnable = 32768
};
struct Switch { unsigned bit; std::string_view label; };
constexpr std::array switches{
    Switch{gust, "Gusts"}, Switch{noise, "Airspeed noise"}, Switch{drift, "Bias drift"},
    Switch{delay, "40 ms delay"}, Switch{dropout, "Packet loss"}, Switch{freeze, "Frozen airspeed"},
    Switch{slow, "Slow aileron"}, Switch{jam, "Jammed aileron"},
    Switch{relief, "Berlin terrain"}, Switch{weather, "Wind field"}, Switch{storm, "Storm cell"},
    Switch{thermals, "Thermals"}, Switch{front, "Gust front"}, Switch{gradient, "Wing gradient"}
};
constexpr unsigned ocean = relief | weather | thermals | front | gradient;
constexpr unsigned spatial = weather | thermals | front | storm;
struct Input {
    Controls command{0, 0, 0, spawn_throttle};
    unsigned hazards{};
};
// Observer-only lineage follows the value through holds and the delay line.
struct ProbeOrigin {
    uint64_t tick{};
    double truth{}, bias{}, noise{};
};
struct Observation {
    double speed_mps{};
    uint64_t sampled_at{};
    bool valid{};
};
enum class Drive { piston, electric, reserve, tern };
struct Power {
    static constexpr double rating = 48000.;
    bool electric{}, tern{};
    double ratedWatts() const { return tern ? TERN_motor_w : rating; }
    double charge{}, volts{}, amps{}, shaft_w{}, loss_w{}, used_wh{}, rpm{}, thrust_n{};
    // Observer only. These refer to the speed at the start of the step.
    double advanceRatio{}, evaluationRpm{}, propLoadW{}, density{};
    uint64_t firstOutside{};
    bool outsidePropTable() const {
        return tern && (advanceRatio<0 || advanceRatio>.5867 || evaluationRpm<1000 || evaluationRpm>13000);
    }
    void start(Drive drive);
    double supply(double throttle);
};
struct Cell {
    bool active{};
    double east{}, north{}, rain{}, cloud{}, flash{};
    Wind wind{};
};
Cell stormAt(double east, double north, double altitude, double seconds, uint64_t seed);
struct Column { double east,north,radius,peak; };
struct Atmosphere {
    uint64_t seed{};
    unsigned mask{};
    double time{};
    int frontMetres{}; // signed displacement along the front normal
    std::array<Column,4> columns() const;
    Wind sample(double east, double north, double altitude, Cell* cell = nullptr, Wind uniform = {}) const;
};
struct Wing {
    std::array<double,9> up{}; // body-up wind component, left tip to right tip
    double roll{}; // fitted air rotation about body x in radians per second
    double fit(double span) const;
};
Wing sampleWing(const Atmosphere&,const Truth&,double span);
struct Frame {
    uint64_t tick{};
    Truth truth{};
    Observation air{};
    Controls applied{};
    double left{}, right{}; // actual Tern travel, normalized with mirrored signs
    Wind wind{};
    double bias{};
    bool terrain{};
    double clearance_m{};
    Power power{};
    Cell cell{};
    Aerodynamics aero{};
    ProbeOrigin origin{};
    Atmosphere airspace{};
    Wing wing{};
    InstrumentSource instruments{};
};

class World {
    Dynamics physics_;
    Outputs outputs_{true,true}; // Airborne pilot deck, paired jam and lag switches
    uint64_t seed_;
    int frontMetres_;
    bool legacyTernWing_;
    Frame frame_;
    struct Slot { Observation packet; ProbeOrigin origin; };
    std::array<Slot, 9> pipeline_{};
    double probe_{};
    ProbeOrigin origin_{};
    Wind gusts_{};
    double random(uint64_t channel) const;
public:
    explicit World(uint64_t seed, Drive drive = Drive::piston, int frontMetres = 0, bool legacyTernWing = false);
    const Frame& frame() const { return frame_; }
    const Frame& advance(Input input);
};
} // namespace albatross
