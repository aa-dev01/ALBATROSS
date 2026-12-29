#pragma once
#include "acoustics.hpp"

namespace albatross::locator {
// The inverse problem takes only synchronous microphone signals, station
// geometry and an assumed uniform wind. Never pass a Tape or arrival history.
struct Mark {
    double time{},contrast{};
    bool valid() const { return contrast>=6.; }
};
using Marks=std::array<Mark,5>;
struct Fix {
    double east{},north{},altitude{},time{},rms{};
    std::array<double,5> residual{};
    bool valid{};
};
Mark detect(std::span<const float> mono);
Mark readWav(const std::filesystem::path&);
Fix solve(const Marks&,double windEast,double windNorth);
void report(std::ostream&,const Marks&,const Fix&);
} // namespace albatross::locator
