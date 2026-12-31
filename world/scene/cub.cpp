// An original visual model for the airborne Cub surrogate, in metres.
// Local axes are starboard, forward and up. Geometry never drives dynamics.
#include "geometry.hpp"
#include <algorithm>
#include <array>
#include <numbers>

namespace albatross::model {
namespace {
constexpr float pi = std::numbers::pi_v<float>, tau = 2 * pi;
enum Material { gold = 1, black, glass, steel, wing, red, green, ivory, rubber, prop, rudder, cloth };
struct Mesh {
    std::vector<Vertex> v;
    // Split the skin at a hinge so the fixed panel never bends with the
    // moving one. Wing span boundaries follow existing airfoil sections.
    enum Hinge { aileron = 1, elevator, tail };
    void cut(size_t first, float y, Hinge part) {
        std::vector<Vertex> skin(v.begin() + first, v.end());
        v.resize(first);
        for (size_t i = 0; i < skin.size(); i += 3) {
            const auto* face = &skin[i];
            const float span = std::abs(face[0].pos.x + face[1].pos.x + face[2].pos.x) / 3;
            if (part == aileron && (span < 2.04f || span > 4.73f)) {
                v.insert(v.end(), face, face + 3);
                continue;
            }
            for (bool moving : {false, true}) {
                std::array<V, 4> polygon;
                int count = 0;
                for (int j = 0; j < 3; ++j) {
                    auto a = face[j].pos, b = face[(j + 1) % 3].pos;
                    if (moving ? a.y <= y : a.y >= y) polygon[count++] = a;
                    if ((a.y - y) * (b.y - y) < 0) polygon[count++] = a + (b - a) * ((y - a.y) / (b.y - a.y));
                }
                for (int j = 2; j < count; ++j)
                    for (int k : {0, j - 1, j})
                        v.push_back({polygon[k], face->material, moving ? float(part) : 0.f});
            }
        }
    }
    void tri(V a, V b, V c, float color) {
        v.push_back({a, color});
        v.push_back({b, color});
        v.push_back({c, color});
    }
    void quad(V a, V b, V c, V d, float color) {
        tri(a, b, c, color);
        tri(a, c, d, color);
    }
    template <typename Surface> void grid(int m, int n, Surface f, float color) {
        for (int i = 0; i < m; ++i)
            for (int j = 0; j < n; ++j) {
                float x = float(i) / m, u = float(i + 1) / m, y = float(j) / n, w = float(j + 1) / n;
                quad(f(x, y), f(u, y), f(u, w), f(x, w), color);
            }
    }
    void oval(V p, V size, float color, int count = 18) {
        grid(
            count, count / 2,
            [&](float a, float b) {
                a *= tau;
                b = (b - .5f) * pi;
                return p + V{size.x * std::cos(a) * std::cos(b), size.y * std::sin(a) * std::cos(b),
                             size.z * std::sin(b)};
            },
            color);
    }
    void rod(V p, V q, float radius, float color, int count = 8) {
        V dir = unit(q - p), a = unit(cross(dir, std::abs(dir.z) < .9f ? V{0, 0, 1} : V{0, 1, 0})),
          b = cross(a, dir);
        grid(
            count, 1,
            [&](float t, float s) {
                return p + (q - p) * s + (a * std::cos(t * tau) + b * std::sin(t * tau)) * radius;
            },
            color);
    }
    // Loft through sections defined by station, half breadth, belly and crown.
    void hull() {
        struct Ring {
            float y, r, z0, z1;
        };
        constexpr Ring sections[]{
            {-4.78f, .022f, .04f, .16f}, {-4.35f, .078f, .01f, .22f}, {-3.1f, .18f, -.15f, .36f},
            {-1.58f, .33f, -.33f, .54f}, {-1.10f, .40f, -.43f, .62f}, {-.38f, .46f, -.52f, .18f},
            {.66f, .454f, -.51f, .18f},  {1.37f, .377f, -.38f, .21f}, {1.8f, .335f, -.295f, .208f},
            {2.06f, .23f, -.22f, .13f},  {2.09f, .04f, -.12f, .01f}};
        auto point = [](Ring s, float a) {
            auto curve = [](float f) { return std::copysign(std::pow(std::abs(f), .62f), f); };
            return V{s.r * curve(std::cos(a * tau)), s.y,
                     (s.z0 + s.z1 + (s.z1 - s.z0) * curve(std::sin(a * tau))) * .5f};
        };
        for (unsigned i = 1; i < std::size(sections); ++i)
            grid(32, 1, [&](float a, float t) { return point(sections[i - 1 + int(t)], a); }, cloth);
        for (float s : {-1.f, 1.f}) {
            V a{s * .40f, -1.13f, .08f}, b{s * .46f, .68f, .08f}, c{s * .38f, .4f, .82f},
                d{s * .34f, -.87f, .82f};
            quad(a, b, c, d, glass);
            for (auto p : std::array{std::pair{a, b}, std::pair{b, c}, std::pair{c, d}, std::pair{d, a}})
                rod(p.first, p.second, .033f, gold);
            rod({s * .44f, -.27f, .08f}, {s * .38f, -.27f, .82f}, .025f, gold);
            rod({s * .073f, -4.47f, .15f}, {s * 1.14f, -4.21f, .16f}, .011f, steel);
            for (int i = 0; i < 4; i++) {
                V v{s * .371f, 1.3f + i * .105f, -.046f};
                oval(v, {.118f, .046f, .16f}, black, 12);
                rod(v + V{0, 0, .115f}, v + V{0, 0, .15f}, .085f, steel);
            }
            rod({s * .36f, 1.4f, -.15f}, {s * .27f, 1.1f, -.43f}, .046f, black);
        }
        quad({-.46f, .68f, .08f}, {.46f, .68f, .08f}, {.38f, .4f, .82f}, {-.38f, .4f, .82f}, glass);
        quad({-.40f, -1.14f, .08f}, {.40f, -1.14f, .08f}, {.34f, -.87f, .82f}, {-.34f, -.87f, .82f}, glass);
        rod({0, -1.14f, .08f}, {0, -.87f, .82f}, .024f, gold);
        rod({0, -.96f, .80f}, {0, -1.19f, 1.42f}, .011f, black);
        oval({0, 2.14f, -.045f}, {.134f, .17f, .134f}, steel);
        // A faint, partially transparent swept propeller disc.
        grid(
            64, 1,
            [](float a, float r) {
                return V{r * .955f * std::cos(tau * a), 2.13f, r * .955f * std::sin(tau * a) - .045f};
            },
            prop);
    }

    void surfaces(float s) {
        // Rounded tips, small dihedral, cambered sections and an aileron seam.
        auto foil = [&](float u, float v) {
            float x = u * 5.36f, t = std::clamp((x - 4.7f) / .66f, 0.f, 1.f);
            float chord = 1.61f * std::sqrt(1 - .99f * t * t);
            float y = .08f + .5f * std::cos(v * tau) * chord;
            float z = .818f + .027f * x +
                      chord * (.059f * std::sin(v * tau) * (1 + .36f * std::cos(v * tau)) +
                               .015f * std::sin(v * tau) * std::sin(v * tau));
            return V{x * s, y, z};
        };
        auto start = v.size();
        grid(42, 36, foil, wing);
        cut(start, -.381f, aileron);
        oval({s * 5.345f, .026f, .965f}, {.04f, .115f, .047f}, s < 0 ? red : green, 12);
        // V struts, jury struts, landing gear and hubs.
        for (float y : {-.48f, .54f}) {
            rod({s * .33f, .075f, -.397f}, {s * 3.18f, y, .85f}, .028f, black);
            rod({s * 1.86f, y * .57f, .26f}, {s * 1.86f, y * .57f, .84f}, .015f, gold);
        }
        rod({s * 1.86f, -.28f, .26f}, {s * 1.86f, .31f, .26f}, .016f, black);
        V hub{s * .83f, .51f, -1.13f};
        for (float y : {.94f, -.34f})
            rod(hub, {s * .33f, y, -.378f}, .041f, gold);
        rod(hub, {0, .48f, -.47f}, .028f, steel);
        oval(hub, {.123f, .341f, .341f}, rubber, 22);
        oval(hub + V{s * .102f, 0, 0}, {.035f, .154f, .154f}, gold);
        oval(hub + V{s * .134f, 0, 0}, {.015f, .064f, .064f}, black);
        start = v.size();
        grid(
            32, 12,
            [s](float u, float v) {
                float x = 1.50f * u, scale = std::sqrt(1 - .996f * u * u);
                return V{s * x, -4.055f - .16f * u + .797f * scale * std::cos(tau * v),
                         .16f + .033f * scale * std::sin(tau * v)};
            },
            rudder);
        cut(start, -4.22f, elevator);
        rod({s * .025f, -4.34f, 1.11f}, {s * 1.045f, -4.08f, .18f}, .008f, steel);
        rod({s * .05f, -4.37f, .07f}, {s * 1.17f, -4.08f, .15f}, .014f, gold);
        rod({s * .15f, -3.15f, .3f}, {s * .19f, -4.51f, .19f}, .007f, black);
    }
    void fin() {
        constexpr std::array<V, 13> edge{{{0, -2.63f, .325f},
                                          {0, -3.42f, .61f},
                                          {0, -3.78f, 1.016f},
                                          {0, -3.95f, 1.244f},
                                          {0, -4.13f, 1.34f},
                                          {0, -4.37f, 1.356f},
                                          {0, -4.61f, 1.27f},
                                          {0, -4.78f, 1.08f},
                                          {0, -4.92f, .77f},
                                          {0, -4.97f, .38f},
                                          {0, -4.97f, -.038f},
                                          {0, -4.67f, -.073f},
                                          {0, -4.35f, .086f}}};
        auto start = v.size();
        for (size_t i = 0; i < edge.size(); ++i) {
            auto a = edge[i], b = edge[(i + 1) % edge.size()];
            V dx{.028f, 0, 0};
            quad(a - dx, b - dx, b + dx, a + dx, gold);
            for (float s : {-1.f, 1.f})
                tri({s * .06f, -4.17f, .37f}, a + dx * s, b + dx * s, rudder);
        }
        cut(start, -4.35f, tail);
        rod({0, -4.32f, .11f}, {0, -4.72f, -.26f}, .039f, black);
        oval({0, -4.74f, -.287f}, {.041f, .119f, .119f}, rubber);
        oval({0, -4.30f, 1.37f}, {.042f, .047f, .043f}, red, 10);
    }
};
} // namespace
std::vector<Vertex> buildCub() {
    Mesh m;
    m.surfaces(-1);
    m.surfaces(1);
    m.fin();
    m.hull();
    return std::move(m.v);
}
// Tern A1 in the same right / forward / up coordinates. Stations in
// design.json are measured aft of the spinner. Origin is the modeled CG.
std::vector<Vertex> buildTern() {
    Mesh m;
    constexpr float cg=.531073f, skin=13, trim=14;
    m.oval({0,cg-.42f,0},{.09f,.366f,.089f},ivory,36);
    m.oval({0,cg-.31f,.045f},{.077f,.171f,.072f},black,28);
    m.rod({0,cg-.58f,0},{0,cg-1.42f,.033f},.023f,black,16);
    m.oval({0,cg-.107f,0},{.056f,.062f,.055f},black);
    m.oval({0,cg-.035f,0},{.036f,.039f,.036f},gold);
    // Airfoil skins meet at the leading and trailing edges. Split at
    // 72% chord to give each movable panel its own set of vertices.
    auto panel = [&](float side,bool tailSurface,bool vertical) {
        const float span=vertical?.32f:tailSurface?.4f:1.2f;
        const float root=vertical?.28f:tailSurface?.22f:.34f;
        const float tip=vertical?.14f:tailSurface?.14f:.20f;
        const float station=vertical?1.34f:tailSurface?1.35f:.54f;
        auto point = [&](float t,float u,float face) {
            const float chord=root+t*(tip-root), arm=(.25f-u)*chord;
            const float thickness=face*chord*(tailSurface?.035f:.06f)*std::sqrt(4*u*(1-u));
            if (vertical) return V{thickness,cg-station+arm,.037f+span*t};
            const float height=tailSurface?.037f:.09365f+.05241f*span*t+.035f*arm;
            return V{side*span*t,cg-station+arm,height+thickness};
        };
        for (int i=0;i<24;++i) for (int j=0;j<20;++j) {
            const float a=i/24.f,b=(i+1)/24.f;
            const auto chord=[](int k){return k<15?.048f*k:.72f+(k-15)*.056f;};
            const float u=chord(j),v=std::min(1.f,chord(j+1));
            const bool moving=j>=15 && (tailSurface || (i>=11 && i<23));
            const float color=i>=22 || (i==19 && !tailSurface) ? float(gold) :
                              i==21 || j==0 ? trim : moving ? float(ivory) : skin;
            const auto start=m.v.size();
            for (float face : {1.f,-1.f})
                m.quad(point(a,u,face),point(a,v,face),point(b,v,face),point(b,u,face),color);
            if (i==23) m.quad(point(b,u,1),point(b,v,1),point(b,v,-1),point(b,u,-1),trim);
            if (moving) for (size_t k=start;k<m.v.size();++k)
                m.v[k].hinge=vertical?6:tailSurface?5:4;
        }
    };
    for (float s : {-1.f,1.f}) {
        panel(s,false,false);
        panel(s,true,false);
        m.oval({1.2f*s,-.012f,.156f},{.009f,.034f,.009f},s<0?red:green,12);
        m.rod({.046f*s,-.08f,-.04f},{.19f*s,-.126f,-.235f},.009f,steel);
        m.oval({.19f*s,-.126f,-.235f},{.021f,.051f,.051f},rubber,16);
        m.oval({.19f*s,-.126f,-.235f},{.023f,.018f,.018f},steel,12);
    }
    panel(1,true,true);
    m.rod({0,.32f,-.045f},{0,.32f,-.248f},.009f,steel);
    m.oval({0,.32f,-.248f},{.016f,.038f,.038f},rubber,16);
    m.rod({-.68f,.068f,.128f},{-.68f,.235f,.128f},.004f,steel);
    m.grid(64,1,[](float a,float r){
        return V{r*.2286f*std::cos(tau*a),.471f,r*.2286f*std::sin(tau*a)};
    },prop);
    return std::move(m.v);
}
// Removable test fitting below the port wing. The mount is illustrative.
std::vector<Vertex> buildProbe() {
    Mesh m;
    m.rod({-3.85f,.55f,.91f},{-3.85f,.68f,.64f},.045f,black);
    m.rod({-3.85f,.68f,.64f},{-3.85f,1.04f,.64f},.036f,steel);
    m.rod({-3.85f,1.04f,.64f},{-3.85f,1.45f,.64f},.022f,steel);
    m.rod({-3.85f,1.45f,.64f},{-3.85f,1.50f,.64f},.025f,black);
    return std::move(m.v);
}
} // namespace albatross::model
