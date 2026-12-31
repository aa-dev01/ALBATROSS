#pragma once
#include <cmath>
#include <vector>

namespace albatross { struct Atmosphere; }
namespace albatross::model {
struct V {
    float x, y, z;
    V operator+(V a) const { return {x + a.x, y + a.y, z + a.z}; }
    V operator-(V a) const { return {x - a.x, y - a.y, z - a.z}; }
    V operator*(float f) const { return {x * f, y * f, z * f}; }
};
inline V cross(V a, V b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline V unit(V a) {
    return a * (1 / std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z));
}
struct Vertex {
    V pos;
    float material;
    float hinge{};
};
std::vector<Vertex> buildCub();
std::vector<Vertex> buildTern();
std::vector<Vertex> buildProbe();
void flowLines(std::vector<Vertex>&,const Atmosphere&,V eye,V forward,float zoom);
} // namespace albatross::model
