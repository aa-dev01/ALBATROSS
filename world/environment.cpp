#include "environment.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace albatross::berlin {
namespace {
double smooth(double t) {
    t = std::clamp(t, 0., 1.);
    return t * t * (3 - 2 * t);
}

template<class T> std::vector<T> load(const char* name, size_t count) {
    static_assert(std::endian::native == std::endian::little);
    std::vector<T> values(count);
    std::ifstream file(std::filesystem::path(ALBATROSS_ASSETS) / name, std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(values.data()), count * sizeof(T)) || file.peek() != EOF)
        throw std::runtime_error(std::string("Invalid Berlin data: ") + name);
    return values;
}

struct Terrain {
    std::vector<double> z;
    Terrain() : z(side * side) {
        const auto cm = load<uint16_t>("tempelhof.dgm", z.size());
        for (int j = 0; j < side; ++j) {
            for (int i = 0; i < side; ++i) {
                int k = j * side + i;
                if (!cm[k] || cm[k] > 20000) throw std::runtime_error("Invalid DGM elevation");
                double margin = std::min({i, j, side - 1 - i, side - 1 - j}) * spacing;
                z[k] = std::lerp(datum, cm[k] * .01, smooth(margin / 128));
            }
        }
    }
};

struct Point { double x, y, z; };
struct Roof {
    Point a, b, c;
    double height(double x, double y) const {
        const double det = (b.x-a.x)*(c.y-a.y) - (b.y-a.y)*(c.x-a.x);
        if (!det) return 0;
        const double u = ((x-a.x)*(c.y-a.y) - (y-a.y)*(c.x-a.x)) / det;
        const double v = ((y-a.y)*(b.x-a.x) - (x-a.x)*(b.y-a.y)) / det;
        if (u < 0 || v < 0 || u+v > 1) return 0;
        return a.z + u*(b.z-a.z) + v*(c.z-a.z);
    }
};

// Exact roof tests use the same vertex elevations and triangles as Chase.
// A separate smooth canopy is used for airflow so it cannot jump at a wall.
struct City {
    static constexpr int extent = 4096, cell = 32, n = 2 * extent / cell;
    static int bin(double x) { return std::clamp(int((x + extent) / cell), 0, n-1); }
    std::vector<std::vector<Roof>> bins{n * n};
    std::vector<double> canopy = std::vector<double>(n*n);
    City() {
        struct Vertex { int16_t x, y, z; };
        static_assert(sizeof(Vertex) == 6);
        const auto mesh = load<Vertex>("berlin.mesh", 274051 * 3);
        auto point = [](Vertex v) {
            double x = v.x / 8., y = v.y / 8.;
            return Point{x, y, ground(x, y) + v.z / 8.};
        };
        for (size_t i = 0; i < mesh.size(); i += 3) {
            if (!(mesh[i].z && mesh[i+1].z && mesh[i+2].z)) continue;
            const auto a = point(mesh[i]), b = point(mesh[i+1]), c = point(mesh[i+2]);
            for (int j = bin(std::min({a.y,b.y,c.y})); j <= bin(std::max({a.y,b.y,c.y})); ++j)
                for (int k = bin(std::min({a.x,b.x,c.x})); k <= bin(std::max({a.x,b.x,c.x})); ++k)
                    bins[j*n+k].push_back({a,b,c});
        }
        // Sixteen probes per cell retain the difference between parks and
        // dense blocks without treating a lone tall roof as a solid wall.
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                if (bins[j*n+i].empty()) continue;
                for (int a = 4; a < cell; a += 8)
                    for (int b = 4; b < cell; b += 8) {
                        double x = i*cell - extent + a, y = j*cell - extent + b;
                        canopy[j*n+i] += std::min(60., top(x,y) - ground(x,y)) / 16;
                    }
            }
    }
    double top(double x, double y) const {
        double z = ground(x,y);
        if (std::max(std::abs(x),std::abs(y)) < extent)
            for (const auto& roof : bins[bin(y)*n + bin(x)]) z = std::max(z, roof.height(x,y));
        return z;
    }
    double cover(double x, double y) const {
        if (std::max(std::abs(x),std::abs(y)) >= extent) return 0;
        double u = (x+extent)/cell-.5, v = (y+extent)/cell-.5;
        int i = std::floor(u), j = std::floor(v);
        auto row = [&](int k) {
            if (k < 0 || k >= n) return 0.;
            return std::lerp(i < 0 ? 0. : canopy[k*n+i], i+1 >= n ? 0. : canopy[k*n+i+1], smooth(u-i));
        };
        return std::lerp(row(j), row(j+1), smooth(v-j)) *
               smooth((extent-std::max(std::abs(x),std::abs(y))) / 160);
    }
};
const City& city() {
    static const City data;
    return data;
}
} // namespace

double ground(double x, double y) {
    if (std::max(std::abs(x),std::abs(y)) >= span) return datum;
    static const Terrain terrain;
    double u = (x+span)/spacing, v = (y+span)/spacing;
    int i = std::min(int(u), side-2), j = std::min(int(v), side-2);
    u -= i;
    v -= j;
    const auto* z = &terrain.z[j*side+i];
    if (u+v <= 1) return z[0] + u*(z[1]-z[0]) + v*(z[side]-z[0]);
    return z[side+1] + (1-u)*(z[side]-z[side+1]) + (1-v)*(z[1]-z[side+1]);
}

double surface(double x, double y) { return city().top(x,y); }

Wind field(double x, double y, double z, double t, uint64_t seed, bool relief) {
    // Synthetic westerly with height shear. Three advected length scales
    // and seed-derived phases give coherent motion at neighbouring probes.
    const double h = std::max(0., z - (relief ? ground(x,y) : datum));
    const double shear = std::clamp(std::log1p(h / 1.5) / std::log1p(100 / 1.5), 0., 1.24);
    const double phase = double((seed * 0x9e3779b97f4a7c15ULL) >> 11) * 0x1p-53 * 6.283185307179586;
    const double u = x - 5.2*t, v = y - 1.4*t;
    const double a = .009*u + .006*v + .003*z + phase;
    const double b = .027*v - .016*u + .009*z - 2*phase;
    const double c = .070*u + .046*v - .018*z + 3*phase;
    double wake = 0, lift = 0;
    if (relief) {
        const auto& blocks = city();
        const double near = blocks.cover(x-32, y-8), far = blocks.cover(x-96, y-24);
        wake = std::clamp((near + .55*far) / 22., 0., 1.) * std::exp(-h/65.);
        const double rise = ground(x+32,y+8) - ground(x-32,y-8)
                          + .36*(blocks.cover(x+32,y+8)-near);
        lift = std::clamp(.078*rise, -1.6, 1.6)*std::exp(-h/105.);
    }
    const double swirl = 1 + 1.8*wake;
    double east = 5.2*(1-.54*wake) + .85*std::sin(a) + .36*swirl*std::cos(b);
    double north = 1.4 + 1.05*std::cos(a) + .46*swirl*std::sin(c);
    double up = lift + .64*std::sin(a+b) + .31*swirl*std::cos(c) + .18*std::sin(2*b-c);
    return {north*shear, east*shear, -up*smooth(h/18.)};
}
} // namespace albatross::berlin
