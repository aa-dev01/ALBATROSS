#pragma once
#include "recording.hpp"
#include "sound.hpp"
#include <iosfwd>

namespace albatross {
struct Station {
    const char* name;
    double east,north,altitude{};
};
struct Reception {
    double emitted{},range{},ratio{};
    bool valid{};
};
struct Microphone {
    Station site;
    struct Knot { double time,range; };
    std::vector<Knot> arrivals;
    std::vector<float> samples; // 48 kHz mono pressure proxy, on the receiver clock
    std::vector<float> peaks;
    Reception at(double time) const;
    float sample(double index) const;
};
struct ListeningPost {
    static constexpr int block=Sound::rate/hz;
    static constexpr double c=343;
    std::vector<Microphone> mics;
    size_t cutoff{}; // boundary before the first unpowered interval
    double eastWind{},northWind{};
    explicit ListeningPost(const Tape&,bool drift=true,bool extended=false);
    static std::array<Station,5> sites();
    static double travel(double east,double north,double up,double we,double wn);
    void report(std::ostream&) const;
};
} // namespace albatross
