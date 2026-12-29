#pragma once
#include "world.hpp"
#include <span>

namespace albatross {
// Observer-only synthesis. Samples never feed the fixed-step simulation.
class Sound {
    double phase{}, rpm{}, load{}, left{}, right{}, air{}, rain{};
    double low{}, body{}, roll{}, thunder{}, pan{};
    uint32_t random = 0x7143;
    double noise();
public:
    static constexpr int rate = 48000;
    void mix(const Frame&, double azimuth, double distance, std::span<float> stereo);
};
} // namespace albatross
