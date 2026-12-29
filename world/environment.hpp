#pragma once
#include <albatross/dynamics.hpp>
#include <cstdint>

namespace albatross::berlin {
// Local scene metres, east / north. Scene z=0 is the old 50 m field.
constexpr double datum = 50;
constexpr int span = 3072, spacing = 8, side = 2 * span / spacing + 1;
inline double east(const Truth& t) { return (t.longitude_deg - 13.402) * 67810; }
inline double north(const Truth& t) { return (t.latitude_deg - 52.473) * 111320; }
double ground(double east, double north);
double surface(double east, double north); // highest of ground and selected roofs
Wind field(double east, double north, double altitude, double seconds, uint64_t seed, bool relief);
} // namespace albatross::berlin
