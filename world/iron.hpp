#pragma once
#include "recording.hpp"
#include <iosfwd>

namespace albatross::iron {
// Observer only. These names and rates describe virtual test equipment.
enum Device { Pitot, Static, Gyro, Accel, GNSS, Servo, Pack, Motor, Count };
struct Instrument {
    const char *name,*fault,*effect;
    std::array<const char*,3> fields,units;
    unsigned period,delay,begin;
};
inline constexpr Instrument devices[Count]{
    {"Pitot tube","Blocked inlet","Total pressure trapped, static port open",
     {"Differential","Total","Static"},{"Pa","Pa","Pa"},4,4,9},
    {"Barometer","Port leak","Pressure drawn toward cabin offset",
     {"Pressure","Line error","Offset"},{"Pa","Pa","Pa"},8,6,9},
    {"Gyroscope","Bias ramp","Roll channel drifts by 1.2 deg/s each second",
     {"Roll","Pitch","Yaw"},{"deg/s","deg/s","deg/s"},1,1,16},
    {"Accelerometer","Loose mount","Shaft vibration along the body down axis",
     {"Down","Forward","Right"},{"m/s²","m/s²","m/s²"},1,1,8},
    {"GNSS","Lost fixes","Packets stop, last position held invalid",
     {"East","North","Altitude"},{"m","m","m"},40,24,24},
    {"Aileron","Jammed linkage","The test linkage locks at its last position",
     {"Surface","Demand","Error"},{"%","%","%"},1,0,23},
    {"Battery","Extra load","A 12 kW load takes priority on the bus",
     {"Terminal","Current","Cell temp"},{"V","A","°C"},1,0,16},
    {"Motor","Extra loss","Conversion efficiency falls to 68%",
     {"Shaft","Torque","Heat"},{"kW","N m","kW"},1,0,8}
};
using Values=std::array<double,3>;
struct Reading {
    Values reference{},value{};
    size_t sampled{},origin{};
    bool available{},valid{},fault{};
};
using Row=std::array<Reading,Count>;
struct Rack {
    std::vector<Row> rows;
    std::array<size_t,Count> begin{};
    unsigned mask{};
    static constexpr size_t length=5*hz;
    static constexpr std::array<size_t,Count> defaults() {
        std::array<size_t,Count> starts{};
        for (int i=0;i<Count;++i) starts[i]=devices[i].begin*hz;
        return starts;
    }
    explicit Rack(const Tape&,unsigned enabled=1u<<Pitot,
                  std::array<size_t,Count> starts=defaults());
    void rebuild(const Tape&);
    void report(std::ostream&) const;
    bool active(int d,size_t t) const {
        return (mask&(1u<<d)) && t>=begin[d] && t-begin[d]<length;
    }
};
} // namespace albatross::iron
