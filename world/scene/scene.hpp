#pragma once
#include "../world.hpp"
#include <memory>
#include <span>
#include <vector>

namespace albatross {
struct Station;
// Observer only. No access to JSBSim, inputs or the clock.
struct View {
    float azimuth = 29, elevation = 11, distance = 1;
    bool flow{};
    const Station* station{};
};
struct Projection {
    struct Point { float x, y; };
    Point origin;
    std::array<Point,3> tips;
};
// Every point comes from a recorded pose. The scene returns normalized
// screen coordinates for hit testing, using the exact same camera.
struct Exposure {
    const Frame* frame{};
    std::vector<const Truth*> trail;
    std::array<float,3> tint{};
    bool selected{};
    Projection::Point point{};
    float depth{};
};
class Scenery {
    struct Gpu;
    std::unique_ptr<Gpu> gpu;

  public:
    Scenery();
    ~Scenery();
    void flyby(const Frame&, const Frame* original, const View&, int x, int y, int width, int height,
               Projection* forces = nullptr, std::span<Exposure> group = {}) const;
    unsigned aerial() const;
    Projection::Point bench(const View&,Controls,std::array<float,3> anchor,
                            int x,int y,int width,int height) const;
};
} // namespace albatross
