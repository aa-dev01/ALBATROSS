#pragma once
#include "recording.hpp"

namespace albatross {
// 1-based first differences over the shared prefix. Zero means none observed.
struct Differences {
    size_t input{}, packet{}, motion{};
    void observe(const Entry& a, const Entry& b);
};

struct Trial {
    Tape tape;
    Differences first;
    unsigned removed;
    size_t start;
    bool stopped{};
    Trial(const Tape& source, unsigned bit, size_t tick);
    bool running() const { return bool(world); }
    // A work slice on the world thread. Never change the source or its pilot.
    void advance(const Tape& source, size_t count);
private:
    std::unique_ptr<World> world;
};

unsigned usedSwitches(const Tape&, size_t start);
} // namespace albatross
