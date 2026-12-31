#include "instruments.hpp"
#include "environment.hpp"
#include "first_breath.hpp"
#include <algorithm>
#include <array>

namespace albatross::panel {
namespace {
int bearing(int a) {
    return (a % 360 + 360) % 360;
}
void compass(const Canvas& c, Rect r, float heading) {
    const float cx = r.cx(), y = r.y + 21;
    const int base = int(std::floor(heading / 5));
    for (int i = base - 10; i <= base + 10; ++i) {
        const float dx = (i * 5 - heading) * 4.65f;
        const int angle = bearing(i * 5);
        if (std::abs(dx) > 212 || std::abs(dx) < 37) continue;
        const auto color = rgb(0xffffff, int(246 - std::max(0.f, std::abs(dx) - 140) * 2.5f));
        c.line(cx + dx, y + 12, cx + dx, y + (angle % 15 ? 17 : 22), color, 1.3);
        if (angle % 15 == 0 && std::abs(dx) > 51)
            c.num(cx + dx, y,
                  angle % 45 ? std::format("{:03}", angle)
                             : std::array{"N", "NE", "E", "SE", "S", "SW", "W", "NW"}[angle / 45],
                  15, color, .5);
    }
    c.box({cx - 32, y - 9, 64, 32}, rgb(0x0a1018, 207), 6);
    c.num(cx, y + 6, std::format("{:03}°", bearing(std::lround(heading))), 19, ink, .5);
    c.d->AddTriangleFilled(c.p(cx - 5, y + 23), c.p(cx + 5, y + 23), c.p(cx, y + 29), orange);
}

void ribbon(const Canvas& c, float x, float y, float value, bool speed, bool valid) {
    constexpr float half = 131;
    const float unit = speed ? 2 : 10;
    c.box({x, y - half, 94, 2 * half}, glass, 5);
    c.num(x + 47, y - half + 18, speed ? "PROBE" : "AGL", 15, ink, .5);
    c.num(x + 47, y + half - 17, speed ? "m/s" : "m", 15, label, .5);
    int base = int(std::floor(value / unit));
    for (int i = base - 4; valid && i <= base + 4; i++) {
        const float yy = y + (value / unit - i) * 25;
        if (std::abs(yy - y) > 96 || i < 0) continue;
        float xx = x + (speed ? 94 : 0);
        c.line(xx, yy, xx + (i % 2 ? 7 : 13) * (speed ? -1 : 1), yy, ink, 1.5);
        if (!(i % 2)) c.num(x + 47, yy, std::format("{:.0f}", i * unit), 16, ink, .5);
    }
    const auto color = speed ? amber : ink;
    c.box({x - 3, y - 20, 100, 40}, background, 4);
    c.outline({x - 3, y - 20, 100, 40}, color, 4);
    c.num(x + 47, y, valid ? std::format("{:.1f}", value) : "LOSS", 26, color, .5);
}

void lower(const Canvas& c, const Frame& f, Rect r) {
    const auto& t = f.truth;
    const auto wind = std::hypot(f.wind.east_mps, f.wind.north_mps);
    const auto v = f.air.valid ? std::format("{:.1f}", f.air.speed_mps) : "LOSS";
    struct Metric {
        const char* key;
        std::string value;
        const char* unit;
        Color color;
    };
    const Metric data[]{
        {"AIRSPEED", v, "m/s", f.air.valid ? ink : alert},
        {"ALTITUDE", std::format("{:.1f}", t.agl_m), "m AGL", ink},
        {"CLIMB", std::format("{:+.1f}", std::abs(t.down_mps) < .05 ? 0. : -t.down_mps), "m/s", ink},
        {"BANK", std::format("{:+.1f}°", t.roll_rad / rad), "", ink},
        {"PITCH", std::format("{:+.1f}°", t.pitch_rad / rad), "", ink},
        {"WIND", std::format("{:.1f}", wind), "m/s", ink}};
    const float span = (r.w - 14) / 6, y = r.bottom() - 36;
    for (int i = 0; i < 6; ++i) {
        const auto& a = data[i];
        float x = r.x + 28 + span * i;
        if (i) c.line(x - 21, y - 20, x - 21, y + 17, rgb(0xe4efff, 55));
        c.num(x, y - 20, a.key, 14, rgb(0xd0d8e1));
        c.title(x, y + 7, a.value, 30, a.color);
        if (*a.unit) c.text(x + c.width(a.value, 30, c.bold) + 6, y + 11, a.unit, 15, rgb(0xd6dee6));
    }
}
Atmosphere mapField(const Session& flight) {
    // Preview pending switches while paused, at the same instant as the
    // recorded wing stations and Chase ribbons.
    return {flight.tape().seed,flight.pilot.hazards,flight.frame().airspace.time,flight.tape().frontMetres};
}
Wind mapWind(const Session& flight, double x, double y) {
    return mapField(flight).sample(x,y,flight.frame().truth.altitude_m);
}

// North-up slice of the synthetic field at the aircraft's current altitude.
// Integrate short streamlines in map metres. Animation phase is simulation time.
void streamlines(const Canvas& c, const Session& flight, Rect r, float zoom, float mx, float my) {
    const double t = flight.frame().airspace.time;
    const float step = 76;
    const float cell = step / zoom;
    const int first = std::floor((mx-r.w*.5f/zoom)/cell);
    const int bottom = std::floor((my-r.h*.5f/zoom)/cell);
    c.clip({r.x,r.y+62,r.w,r.h-140});
    for (int j = bottom-1; j <= bottom+int(r.h/step)+1; ++j)
        for (int i = first-1; i <= first+int(r.w/step)+1; ++i) {
            double x = (i+.5*(j&1))*cell, y = j*cell;
            double phase = t*.32 + i*.381 + j*.693;
            phase -= std::floor(phase);
            float sx = r.cx() + (x-mx)*zoom, sy = r.cy()-9-(y-my)*zoom;
            for (int k = 0; k < 8; ++k) {
                auto w = mapWind(flight,x,y);
                const double speed = std::hypot(w.east_mps,w.north_mps);
                if (speed < .1) break;
                const float length = .84*speed;
                float u = w.east_mps/speed, v = -w.north_mps/speed;
                float dx = u*length, dy = v*length;
                x += dx/zoom;
                y -= dy/zoom;
                const Color color = w.down_mps < -.18 ? cyan : w.down_mps > .18 ? amber : ink;
                const int alpha = 60 + int(138*std::exp(-.27*std::pow(k-7*phase,2)));
                c.line(sx,sy,sx+dx,sy+dy,(color & 0x00ffffff) | (unsigned(alpha)<<24),1.9f);
                sx += dx;
                sy += dy;
                if (k == 7)
                    for (int sign : {-1,1})
                        c.line(sx,sy,sx-6*u+sign*3*v,sy-6*v-sign*3*u,color,1.6f);
            }
        }
    c.unclip();
}

void environmentReadout(const Canvas& c, const Session& flight, Rect r, bool track) {
    const auto& f = flight.frame();
    const auto& t = f.truth;
    const bool flow = (flight.pilot.hazards & spatial);
    const float left = r.x+18, top = r.bottom()-161;
    if (f.power.tern && !flow && !track && flight.ghost().empty()) {
        const float y=r.y+74;
        const bool captured=flight.paused && flight.index()==206 && flight.hasTernTrace();
        // The compass rounds to whole degrees. Preserve the crossing on
        // either side of the heading limit when stepping a one-minute tape.
        const bool review=flight.paused && flight.replaying() &&
                          flight.tape().rows.size()==first_breath::sampleCount;
        c.box({left,y,248,(captured || review)?120.f:55.f},glass,8);
        c.num(left+12,y+16,"AILERON TRAVEL   /   L      R",13,label);
        c.num(left+12,y+38,std::format("Down {:.3f}°   Up {:.3f}°",18*f.left,18*f.right),15,ink);
        if (captured) {
            const bool lost=flight.tape().rows[200].input.hazards & missRight;
            const unsigned word=lost?TERN_lost_WORD:TERN_clean_WORD;
            const auto time=lost?TERN_lost_PS:TERN_clean_PS;
            const double rate=(word>=32768?int(word)-65536:int(word))/64.;
            c.num(left+12,y+62,"ARCHIVE    SPI 207    /    AXI",13,label);
            c.num(left+12,y+84,std::format("MISO {:04X}   {:+.5f}°/s",word,rate),15,lost?amber:cyan);
            c.num(left+12,y+104,std::format("AXI low    {:.9f} s",time*1e-12),14,ink);
        } else if (review) {
            const double heading=first_breath::degrees(t.heading_rad);
            const double error=first_breath::westError(heading);
            const bool outside=std::abs(error)>first_breath::headingLimit;
            c.num(left+12,y+62,std::format("PILOT REPLAY   /   TICK {}",f.tick),13,label);
            c.num(left+12,y+84,std::format("Heading   {:.6f}°",heading),15,ink);
            c.num(left+12,y+104,std::format("West {:+.6f}°   {}",error,outside?"OUTSIDE":"INSIDE"),
                  14,outside?amber:cyan);
        }
    }
    if (flow) {
        const auto w = f.wind;
        const int to = bearing(std::lround(std::atan2(w.east_mps,w.north_mps)/rad));
        c.box({left,top,227,71},glass,8);
        const float x = left+35, y = top+35;
        c.ring(x,y,21,muted,1);
        c.num(x,y-26,"N",11,ink,.5);
        float u = std::sin(to*rad), v = -std::cos(to*rad);
        c.line(x-13*u,y-13*v,x+13*u,y+13*v,cyan,2.4);
        for (int sign : {-1,1})
            c.line(x+13*u,y+13*v,x+5*u+sign*6*v,y+5*v-sign*6*u,cyan,2.4);
        c.num(left+71,top+22,std::format("WIND TO  {:03}°",to),15,ink);
        c.num(left+71,top+46,std::format("UP  {:+.2f} m/s",-w.down_mps),15,w.down_mps > 0 ? amber : cyan);
    }
    if (f.airspace.mask & (thermals|front|gradient)) {
        const auto& wing=f.wing;
        const float y=r.y+(!track && !flight.ghost().empty()?114:74);
        const bool coupled=(f.airspace.mask & gradient) && !flight.tape().legacyTernWing;
        c.box({left,y,227,113},rgb(0x0b111a,205),8);
        c.num(left+13,y+18,"AIR ROLL",14,label);
        c.num(left+214,y+18,std::format("{:+.2f}°/s",wing.roll/rad),16,coupled?ink:muted,1);
        c.line(left+12,y+54,left+215,y+54,raised);
        for (int i=0;i<9;++i) {
            const float x=left+22+i*23;
            float offset=std::clamp(float(wing.up[i])*4.f,-21.f,21.f);
            c.line(x,y+54,x,y+54-offset,offset>0?cyan:amber,10);
            c.line(x-6,y+54-offset,x+6,y+54-offset,ink,1.3);
        }
        c.num(left+13,y+85,std::format("L {:+.2f}",wing.up.front()),14,ink);
        c.num(left+114,y+85,"m/s",13,muted,.5f);
        c.num(left+214,y+85,std::format("{:+.2f} R",wing.up.back()),14,ink,1);
        c.num(left+114,y+102,flight.tape().legacyTernWing?"LEGACY   /   OBSERVE":coupled?"BODY UP   /   COUPLED":"BODY UP   /   OBSERVE",12,
              coupled?cyan:label,.5f);
    }
    if (track && flow) {
        c.box({r.right()-234,r.y+74,142,46},glass,6);
        c.num(r.right()-220,r.y+88,"RISING AIR",13,cyan);
        c.num(r.right()-220,r.y+106,"SINKING AIR",13,amber);
    }
    if (f.power.electric || f.cell.active) {
        float x = r.right()-259, y = r.y+(track ? 130 : 70);
        const auto& p = f.power;
        const float warning=p.firstOutside?25.f:0.f;
        c.box({x,y,241,warning+(p.electric ? 93.f : 0.f)+(f.cell.active ? 32.f : 0.f)},glass,8);
        if (p.electric) {
            const auto color = p.charge < .1 ? amber : good;
            c.num(x+13,y+17,p.charge == 0 ? "EMPTY" : std::format("{:.2f}%",p.charge*100),16,color);
            c.num(x+227,y+17,std::format("{:.0f} V   {:.0f} A",p.volts,p.amps),14,ink,1);
            c.box({x+13,y+32,214,4},raised,2);
            c.box({x+13,y+32,float(214*p.charge),4},color,2);
            c.num(x+13,y+52,p.tern ? std::format("{:.0f} W",p.shaft_w) : std::format("{:.1f} kW",p.shaft_w/1000),15,ink);
            c.num(x+227,y+52,std::format("{:.0f} RPM",p.rpm),15,ink,1);
            c.num(x+13,y+75,std::format("{:.0f} N",p.thrust_n),14,cyan);
            c.num(x+227,y+75,std::format("{:.1f} Wh used",p.used_wh),14,label,1);
            y += 93;
            if (p.firstOutside) {
                c.num(x+13,y+8,std::format("PROP LIMIT   /   {:.3f} s",p.firstOutside*dt),14,amber);
                y += warning;
            }
        }
        if (f.cell.active) {
            c.num(x+13,y+15,"STORM",14,amber);
            c.num(x+227,y+15,std::format("RAIN  {:.0f}%",100*f.cell.rain),14,ink,1);
        }
    }
    if (!f.terrain) return;
    const float x = r.right()-342;
    c.box({x,top,324,71},glass,8);
    const double course = std::atan2(t.east_mps,t.north_mps);
    double peak = 0;
    for (int i = 0; i <= 200; ++i) {
        const double e = berlin::east(t)+i*5*std::sin(course);
        const double n = berlin::north(t)+i*5*std::cos(course);
        const double land = berlin::ground(e,n), surface = berlin::surface(e,n);
        peak = std::max(peak,surface);
        auto level = [&](double h){ return top+61-float(std::clamp((h-20)*.4,0.,32.)); };
        const float sx = x+14+i*1.48f;
        c.line(sx,top+61,sx,level(land),cyan,1.7);
        if (surface > land) c.line(sx,level(land),sx,level(surface),amber,1.7);
    }
    c.num(x+14,top+17,"1 km AHEAD",14,label);
    c.num(x+310,top+17,std::format("MIN GAP  {:.1f} m",t.altitude_m-peak),15,
          t.altitude_m-peak < 20 ? alert : ink,1);
}
} // namespace

void overlay(const Canvas& c, const Session& f, Rect r, bool track, bool chase) {
    c.clip(r);
    c.gradient({r.x, r.y, r.w, 99}, rgb(0x050a12, 166), 0);
    c.gradient({r.x, r.bottom() - 134, r.w, 134}, 0, rgb(0x060b12, 242));
    const auto& t = f.frame().truth;
    if (!track) compass(c, r, t.heading_rad / rad);
    if (chase || track) {
        c.icon(Icon::pin, r.x + 29, r.y + 28, 19);
        c.title(r.x + 46, r.y + 28, "Berlin Tempelhof", 18);
        c.num(r.x + 20, r.y + 52, std::format("{:.4f}° N   {:.4f}° E", t.latitude_deg, t.longitude_deg), 14,
              ink);
    } else {
        c.num(r.x + 20, r.y + 25, "ATTITUDE", 15);
        c.num(r.x + 20, r.y + 48, "WORLD  /  AGL", 14, label);
    }
    if (track || chase) environmentReadout(c,f,r,track);
    lower(c, f.frame(), r);
    c.unclip();
    // Rounded mask at the four viewport corners (also covers the GL scene).
    for (int ix : {-1, 1})
        for (int iy : {-1, 1}) {
            const float x = ix < 0 ? r.x : r.right(), y = iy < 0 ? r.y : r.bottom();
            for (int i = 0; i < 10; ++i) {
                float a = i * rad * 9, b = (i + 1) * rad * 9;
                auto at = [&](float v) {
                    return c.p(x + ix * radius * (std::cos(v) - 1), y + iy * radius * (std::sin(v) - 1));
                };
                c.d->AddTriangleFilled(c.p(x + ix, y + iy), at(a), at(b), background);
            }
        }
    c.outline(r, rgb(0xfafafa, 32), radius);
}

void attitude(const Canvas& c, const Frame& f, Rect r) {
    const auto& t = f.truth;
    const float cx = r.cx(), cy = r.cy() - 6;
    const float a = std::cos(t.roll_rad), b = std::sin(t.roll_rad), pitch = t.pitch_rad / rad;
    const float gain = std::min(11.f, r.h / 55), span = c.w + c.h;
    auto q = [&](float x, float y) { return c.p(cx + x * a + y * b, cy - x * b + y * a); };
    c.clip(r);
    auto band = [&](float lo, float hi, Color from, Color to) {
        c.d->AddRectFilledMultiColor({-span, lo}, {span, hi}, from, from, to, to);
        for (auto v = c.d->VtxBuffer.end() - 4; v != c.d->VtxBuffer.end(); ++v)
            v->pos = q(v->pos.x, v->pos.y + pitch * gain);
    };
    band(-span, -285, rgb(0x0b2541), rgb(0x0b2541));
    band(-285, 0, rgb(0x0b2541), rgb(0x4c95ba));
    band(0, 255, rgb(0x916a4f), rgb(0x302a2b));
    band(255, span, rgb(0x302a2b), rgb(0x302a2b));
    c.d->AddLine(q(-span, pitch * gain), q(span, pitch * gain), ink, 2 * c.k);
    for (int deg = -85; deg <= 85; deg += 5) {
        if (!deg || std::abs(deg - pitch) > 18) continue;
        float y = (pitch - deg) * gain, len = deg % 10 ? 42 : 80;
        for (int j : {-1, 1}) {
            c.d->AddLine(q(j * 14, y), q(j * len, y), ink, 1.65f * c.k);
            if (!(deg % 10)) {
                c.d->AddLine(q(j * len, y), q(j * len, y + (deg > 0 ? 6 : -6)), ink, 1.5f * c.k);
                auto pos = q(j * (len + 48), y);
                c.num(pos.x / c.k, pos.y / c.k, std::to_string(deg), 16, ink, .5);
            }
        }
    }
    const float arc = std::min(190.f, r.h * .342f);
    auto at = [&](float angle, float l) { return c.p(cx + std::sin(angle) * l, cy - std::cos(angle) * l); };
    for (int i : {-60, -45, -30, -20, -10, 0, 10, 20, 30, 45, 60})
        c.d->AddLine(at(rad * i, arc), at(rad * i, arc - (i % 30 == 0 ? 14 : 7)), ink, 2 * c.k);
    c.d->AddTriangleFilled(at(-t.roll_rad, arc - 15), at(-t.roll_rad - .052f, arc - 29),
                           at(-t.roll_rad + .052f, arc - 29), amber);
    for (int j : {-1, 1}) {
        auto mark = [&](float u, float v, float m, float n) {
            c.line(cx + j * u, cy + v, cx + j * m, cy + n, background, 7);
            c.line(cx + j * u, cy + v, cx + j * m, cy + n, amber, 3.8);
        };
        mark(103, 0, 55, 0);
        mark(55, 0, 55, 14);
        mark(0, 0, 23, 14);
    }
    c.dot(cx, cy, 4, amber);
    ribbon(c, r.x + 32, cy, f.air.speed_mps, true, f.air.valid);
    ribbon(c, r.right() - 126, cy, t.agl_m, false, true);
    c.unclip();
}

void groundTrack(const Canvas& c, const Session& flight, Rect r, unsigned aerial, float zoomFactor) {
    auto project = [](const Truth& t) -> ImVec2 {
        return {float((t.longitude_deg - 13.402) * 67810), float((t.latitude_deg - 52.473) * 111320)};
    };
    const auto& t = flight.frame().truth;
    const auto& rows = flight.tape().rows;
    const auto& old = flight.ghost();
    const auto n = flight.index();
    const bool paired = n && n <= old.size();
    constexpr size_t length = 30 * hz, stride = hz / 20;
    const size_t first = n > length ? n - length : 0;
    auto here = project(t);
    float west = here.x - 670, east = here.x + 670, south = here.y - 390, north = here.y + 390;
    auto include = [&](ImVec2 p) {
        west = std::min(west, p.x);
        east = std::max(east, p.x);
        south = std::min(south, p.y);
        north = std::max(north, p.y);
    };
    for (size_t i = first; i < n; i += stride) {
        include(project(rows[i].frame.truth));
        if (i < old.size()) include(project(old[i].frame.truth));
    }
    if (paired) include(project(old[n - 1].frame.truth));
    float zoom = std::min((r.w - 208) / (east - west), (r.h - 191) / (north - south)) * zoomFactor;
    float follow = std::clamp(zoomFactor - 1, 0.f, 1.f);
    const float midX = std::lerp((west + east) / 2, here.x, follow);
    const float midY = std::lerp((north + south) / 2, here.y, follow);
    auto x = [&](float p) { return r.cx() + (p - midX) * zoom; };
    auto y = [&](float p) { return r.cy() - 9 - (p - midY) * zoom; };
    auto at = [&](ImVec2 p) { return c.p(x(p.x), y(p.y)); };
    c.clip(r);
    c.box(r, soft);
    constexpr float half = 3073.15f;
    c.d->AddImage(ImTextureID(aerial), at({-half, half}), at({half, -half}), {0, 0}, {1, 1}, rgb(0xb8cde0));
    c.box(r, rgb(0x0d1829, 58));
    int unit = zoom > .58 ? 100 : zoom > .22 ? 250 : 500;
    for (float i = std::floor((midX - r.w / 2 / zoom) / unit) * unit; x(i) < r.right(); i += unit)
        c.line(x(i), r.y, x(i), r.bottom(), rgb(0xcbe9ff, 42));
    for (float i = std::floor((midY - r.h / 2 / zoom) / unit) * unit; y(i) > r.y; i += unit)
        c.line(r.x, y(i), r.right(), y(i), rgb(0xcbe9ff, 42));
    if (flight.pilot.hazards & (thermals|front|gradient)) {
        // A bilinearly shaded slice of the same instantaneous field used by
        // map probes. Bound the number of quads on very large displays.
        auto shade=[&](float u,float v) {
            auto w=mapWind(flight,midX+(u-r.cx())/zoom,midY+(r.cy()-9-v)/zoom);
            unsigned alpha=unsigned(std::clamp(std::abs(w.down_mps)*58.,0.,168.));
            return rgb(w.down_mps<0?0x00ddef:0xff7724,alpha);
        };
        const float step=std::max(10.f,r.w/120);
        for (float v=r.y;v<r.bottom();v+=step) {
            Color tl=shade(r.x,v), bl=shade(r.x,v+step);
            for (float u=r.x;u<r.right();u+=step) {
                Color tr=shade(u+step,v), br=shade(u+step,v+step);
                c.d->AddRectFilledMultiColor(c.p(u,v),c.p(u+step,v+step),tl,tr,br,bl);
                tl=tr; bl=br;
            }
        }
        if (flight.pilot.hazards & thermals) {
            const auto air=mapField(flight);
            int id=0;
            for (auto col:air.columns()) {
                const float ox=x(col.east), oy=y(col.north), radius=col.radius*zoom;
                c.ring(ox,oy,radius,rgb(0x69edff,190),1.4);
                c.dot(ox,oy,3,cyan);
                ++id;
                if (radius>16) {
                    c.box({ox-16,oy-31,32,22},glass,5);
                    c.num(ox,oy-20,std::format("T{}",id),14,cyan,.5f);
                }
            }
        }
    }
    const auto& cell = flight.frame().cell;
    if (cell.active) {
        auto origin = at({float(cell.east),float(cell.north)});
        for (int i=0;i<3;++i) {
            float scale = (1.07f-.32f*i)*zoom*c.k;
            ImVec2 radii{540*scale,440*scale};
            c.d->AddEllipseFilled(origin,radii,rgb(0xff9548,24),0,100);
            c.d->AddEllipse(origin,radii,rgb(0xffb378,160),0,100,1.5f*c.k);
        }
    }
    if (flight.pilot.hazards & spatial) {
        c.box(r,rgb(0x05121e,75));
        streamlines(c,flight,r,zoom,midX,midY);
    }
    auto trail = [&](const std::vector<Entry>& src, Color color, float width) {
        auto limit = std::min(src.size(), n);
        if (first >= limit) return;
        auto prev = at(project(src[first].frame.truth));
        for (size_t i = first + stride; i < limit + stride; i += stride) {
            auto next = at(project(src[std::min(i, limit - 1)].frame.truth));
            c.d->AddLine(prev, next, background, (width + 2) * c.k);
            c.d->AddLine(prev, next, color, width * c.k);
            prev = next;
        }
    };
    auto plane = [&](const Truth& state, Color color) {
        auto p = project(state);
        float u = std::sin(state.heading_rad), v = std::cos(state.heading_rad);
        auto point = [&](float fwd, float side) {
            return c.p(x(p.x) + fwd * u + side * v, y(p.y) - fwd * v + side * u);
        };
        auto bar = [&](float a, float b, float d, float e, float thick) {
            c.d->AddLine(point(a, b), point(d, e), color, thick * c.k);
        };
        c.dot(x(p.x), y(p.y), 25, glass);
        c.ring(x(p.x), y(p.y), 25, color);
        bar(17, 0, -15, 0, 4);
        for (int s : {-1, 1}) {
            bar(6, 0, -2, s * 19, 4);
            bar(-10, 0, -14, s * 7, 3);
        }
    };
    trail(old, ghost, 4);
    trail(rows, cyan, 3);
    if (paired) {
        const auto& reference = old[n - 1].frame.truth;
        auto p = project(reference);
        c.d->AddLine(at(p), at(here), amber, 1.5f * c.k);
        plane(reference, ghost);
        c.box({r.cx() - 180, r.y + 59, 360, 34}, glass, 5);
        c.num(r.cx(), r.y + 76,
              std::format("SEPARATION  {:.1f} m   /   AGL  {:+.1f} m", std::hypot(here.y - p.y, here.x - p.x),
                          t.agl_m - reference.agl_m),
              16, ink, .5);
    }
    plane(t, cyan);
    const auto mouse = ImGui::GetMousePos();
    float px = mouse.x/c.k, py = mouse.y/c.k;
    if ((flight.pilot.hazards & (spatial | relief)) && ImGui::IsItemHovered() &&
        py > r.y+76 && py < r.bottom()-166 && std::hypot(px-x(here.x),py-y(here.y)) > 36) {
        const double e = midX+(px-r.cx())/zoom, n = midY+(r.cy()-9-py)/zoom;
        const auto terrain = flight.frame().terrain;
        const double ground = terrain ? berlin::ground(e,n) : berlin::datum;
        const double top = terrain ? berlin::surface(e,n) : ground;
        const float ox = px+254 < r.right() ? px+14 : px-250;
        const float oy = std::clamp(py-44,r.y+72,r.bottom()-254);
        c.ring(px,py,8,ink);
        c.dot(px,py,2,cyan);
        c.box({ox,oy,236,84},rgb(0x0b111a,239),7);
        c.num(ox+12,oy+17,std::format("GROUND   {:.1f} m ASL",ground),14,ink);
        c.num(ox+12,oy+40,std::format("ROOF    +{:.1f} m",top-ground),14,amber);
        if (flight.pilot.hazards & spatial) {
            auto wind = mapWind(flight,e,n);
            c.num(ox+12,oy+64,std::format("FIELD {:.1f}   UP {:+.1f} m/s",
                  std::hypot(wind.north_mps,wind.east_mps),-wind.down_mps),14,cyan);
        } else c.num(ox+12,oy+64,"WIND FIELD OFF",14,muted);
    }
    c.num(r.cx(), r.y + 29, std::format("NORTH UP     {} m GRID     30 s", unit), 16, ink, .5);
    float nx = r.right() - 37, ny = r.y + 99;
    c.dot(nx, ny, 21, glass);
    c.d->AddTriangleFilled(c.p(nx, ny - 14), c.p(nx, ny + 3), c.p(nx - 9, ny + 10), ink);
    c.d->AddTriangleFilled(c.p(nx, ny - 14), c.p(nx, ny + 3), c.p(nx + 9, ny + 10), orange);
    c.unclip();
}

void history(const Canvas& c, Session& s, Rect r, int& page) {
    c.card(r);
    const auto& f = s.frame();
    constexpr size_t length = 10 * hz;
    const auto& rows = s.tape().rows;
    const size_t end = std::max(s.index(), std::min(length, rows.size()));
    const size_t begin = end > length ? end - length : 0;
    const bool starting = s.index() < length;
    const auto& past = s.ghost();
    const bool wing=f.airspace.mask & (thermals|front|gradient);
    const int count=1+int(wing)+int(f.power.electric);
    const bool tips=wing && page%count==0;
    const bool power=f.power.electric && page%count==int(wing);
    if (count>1) {
        if (button(c,{r.x+14,r.y+10,190,36},"Graph mode",Icon::chart,
                   tips?"Wing tips   /   P":power?"Power   /   P":"Airspeed   /   P",Style::selected,true,
                   "P    Cycle graphs. Wing tips show the body-up wind component in m/s."))
            page=(page+1)%count;
    } else {
        c.icon(Icon::chart, r.x + 30, r.y + 28, 21, cyan);
        c.title(r.x + 51, r.y + 28, "Airspeed", 20);
        c.text(r.x + 155, r.y + 28, "10 s", 15, muted);
    }
    auto actual = [power,tips](const Frame& a) {
        return tips ? a.wing.up.front() : power ? a.power.shaft_w/1000 : a.truth.airspeed_mps;
    };
    auto second = [power,tips](const Frame& a) {
        if (tips) return a.wing.up.back();
        return power ? a.applied.throttle*(a.power.ratedWatts()/1000) : a.air.speed_mps;
    };
    const float x0 = r.x + 61, x1 = r.right() - 28, y0 = r.y + 62, y1 = r.bottom() - 32;
    const Rect plot{x0, y0, x1 - x0, y1 - y0};
    const auto mouse = ImGui::GetMousePos();
    const auto hit = target(c, plot, "Inspect sample");
    const auto sample = begin + size_t(std::clamp(std::lround((mouse.x / c.k - x0) / plot.w * (length - 1)),
                                                  0L, long(length - 1)));
    const bool over = hit.over && sample < end;
    if (over) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const auto& cursor = over ? rows[sample].frame : f;
    auto key = [&](float x, Color color, const char* text, const std::string& value) {
        c.dot(x, r.y + 28, 4, color);
        c.text(x + 12, r.y + 28, text, 16, label);
        c.num(x + 68, r.y + 28, value, 17, color);
    };
    const char* unit = power ? "kW" : "m/s";
    key(r.right()-366,cyan,tips ? "Left" : power ? "Shaft" : "True",std::format("{:4.1f} {}",actual(cursor),unit));
    key(r.right()-182,amber,tips ? "Right" : power ? "Asked" : "Probe",
        tips || power || cursor.air.valid ? std::format("{:4.1f} {}",second(cursor),unit) : "Loss");
    if (!past.empty()) {
        c.dot(r.right() - 494, r.y + 28, 4, ghost);
        c.text(r.right() - 482, r.y + 28, "Original", 16, ghost);
    }
    double lo = actual(f), hi = lo;
    auto bounds = [&](double v) {
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    };
    for (size_t i = begin; i < end; ++i) {
        auto& row = rows[i].frame;
        bounds(actual(row));
        if (tips || power || row.air.valid) bounds(second(row));
        if (i < past.size()) bounds(actual(past[i].frame));
    }
    lo = std::floor((lo - .8) / 2) * 2;
    hi = std::ceil((hi + .8) / 2) * 2;
    if (power) { lo = 0; hi = f.power.ratedWatts()/1000; }
    for (int i = 0; i < 3; i++) {
        float y = y0 + plot.h * i / 2;
        const auto level=hi-(hi-lo)*i/2;
        c.num(x0 - 17, y, power && f.power.tern ? std::format("{:.2f}",level) :
              std::format("{:.0f}",level), 14, muted, 1);
        c.line(x0, y, x1, y, edge);
    }
    for (int i = 0; i < 6; i++) {
        float x = x0 + plot.w * i / 5;
        for (float y = y0; y < y1; y += 5)
            c.line(x, y, x, y + 2, raised);
        auto marking = starting ? std::format("{}s", i * 2)
                       : i == 5 ? "now"
                                : std::format("-{}s", 10 - i * 2);
        c.num(x, y1 + 17, marking, 14, muted, i == 5 ? 1 : .5f);
    }
    if (!end) {
        return;
    }
    const auto x = [&](size_t i) { return x0 + (i - begin) * plot.w / (length - 1); };
    const auto y = [&](double v) { return float(y1 - (v - lo) / (hi - lo) * plot.h); };
    // Shade the interval of a frozen probe or depleted battery.
    auto flagged = [&](size_t i) {
        if (tips) return false;
        return power ? rows[i].frame.power.charge == 0 : bool(rows[i].input.hazards & freeze);
    };
    for (size_t i = begin; i < end;) {
        if (!flagged(i)) {
            ++i;
            continue;
        }
        size_t from = i;
        while (i < end && flagged(i))
            ++i;
        const float a = x(from), b = x(i - 1);
        c.box({a, y0, b - a, y1 - y0}, rgb(0xff9548, 15));
        c.line(a, y0, a, y1, rgb(0xffb05e, 116));
        if (b - a > 110) {
            c.icon(power ? Icon::wave : Icon::ice, a + 18, y0 + 16, 16, amber);
            c.text(a + 33, y0 + 16, power ? "Empty" : "Frozen", 15, amber);
        }
    }
    c.clip({x0 - 1, y0 - 4, plot.w + 3, plot.h + 8});
    for (int line = past.empty() ? 1 : 0; line <= 2; ++line) {
        Color color = line == 0 ? ghost : line == 1 ? cyan : amber;
        auto flush = [&] { c.d->PathStroke(color, ImDrawFlags_None, (line == 2 ? 1.45f : 2.f) * c.k); };
        for (size_t i = begin; i < end; i++) {
            const auto& row = rows[i].frame;
            if ((line == 0 && i >= past.size()) || (line == 2 && !tips && !power && !row.air.valid)) {
                flush();
                continue;
            }
            double value = line == 0 ? actual(past[i].frame) : line == 1 ? actual(row) : second(row);
            c.d->PathLineTo(c.p(x(i), y(value)));
        }
        flush();
    }
    c.unclip();
    if (s.index() < end) {
        float current = s.index() ? x(s.index() - 1) : x0;
        c.box({current, y0, x1 - current, plot.h}, rgb(0x101419, 93));
        c.line(current, y0, current, y1, orange, 1.5);
    }
    if (over) {
        float xx = x(sample);
        c.line(xx, y0, xx, y1, label);
        float anchor = std::clamp(xx, x0 + 54, x1 - 54);
        c.box({anchor - 54, y1 + 3, 108, 26}, raised, 5);
        c.num(anchor, y1 + 16, stamp(cursor.tick), 14, ink, .5);
    }
    auto dot = [&](double v, Color color) {
        auto xx = over ? x(sample) : s.index() ? x(s.index() - 1) : x0;
        c.dot(xx, y(v), 5, surface);
        c.dot(xx, y(v), 3.6, color);
    };
    dot(actual(cursor), cyan);
    if (tips || power || cursor.air.valid) dot(second(cursor), amber);
    hit.focus(c, plot);
    if (hit.click && over) s.seek(sample + 1);
}
} // namespace albatross::panel
