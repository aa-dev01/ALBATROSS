#include "geometry.hpp"
#include "../world.hpp"
#include "../environment.hpp"
#include <algorithm>
#include <cstdint>
#include <numbers>

namespace albatross::model {
namespace {
float length(V a) { return std::sqrt(a.x*a.x+a.y*a.y+a.z*a.z); }
float hash(int x,int y,int z) {
    uint32_t v=uint32_t(x)*73856093u ^ uint32_t(y)*19349663u ^ uint32_t(z)*83492791u;
    v^=v>>16;
    v*=0x7feb352du;
    v^=v>>15;
    return (v>>8)*0x1p-24f;
}
}

// Camera-facing ribbons in world coordinates. Each streamline integrates
// the instantaneous field, so it can be reconstructed at any replay tick.
void flowLines(std::vector<Vertex>& out,const Atmosphere& field,V eye,V forward,float zoom) {
    out.clear();
    auto segment=[&](V a,V b,float width,float up,float alpha,float endAlpha) {
        V perpendicular=cross(b-a,eye-a);
        float n=length(perpendicular);
        if (n<1e-5f) return;
        V offset=perpendicular*(width/n);
        out.insert(out.end(),{{a-offset,up,alpha},{a+offset,up,alpha},{b+offset,up,endAlpha},
                              {b+offset,up,endAlpha},{b-offset,up,endAlpha},{a-offset,up,alpha}});
    };
    float scale=std::clamp(std::sqrt(zoom),1.f,3.8f);
    const float spacing=14*scale, range=spacing*7.5f;
    const int ix=int(std::floor(eye.x/spacing)),iy=int(std::floor(eye.y/spacing)),
              iz=int(std::floor(eye.z/spacing));
    for (int z=iz-8;z<=iz+8;++z) for (int y=iy-8;y<=iy+8;++y) for (int x=ix-8;x<=ix+8;++x) {
        V p{(x+hash(x,y,z))*spacing,(y+hash(z,x,y))*spacing,(z+hash(y,z,x))*spacing};
        V d=p-eye;
        float dist=length(d);
        if (dist>range || dist<6 || d.x*forward.x+d.y*forward.y+d.z*forward.z<.24f*dist) continue;
        float alpha=std::min(1.f,(dist-6)/17)*std::min(1.f,(range-dist)/(spacing*3));
        const double phase=field.time/(3.6*scale)+hash(y,-z,x);
        float pulse=phase-std::floor(phase);
        auto intensity=[&](float t) {
            float q=(t-pulse)*8;
            return alpha*std::sin(t*std::numbers::pi_v<float>)*(.29f+.68f*std::exp(-q*q));
        };
        for (int i=0;i<12;++i) {
            auto w=field.sample(p.x,p.y,p.z+berlin::datum);
            V step{float(w.east_mps),float(w.north_mps),float(-w.down_mps)};
            if (length(step)<.06f) break;
            V next=p+step*(.3f*scale);
            const float a=intensity(i/12.f),b=intensity((i+1)/12.f);
            segment(p,next,std::max(.032f,dist*.0017f),step.z,a,b);
            p=next;
        }
    }

    // Outline the nominal zero-crossing of each thermal's vertical
    // component. Leave the actual combined wind to the ribbons.
    if (!(field.mask & thermals)) return;
    for (auto col:field.columns()) {
        const float radius=col.radius;
        const float dist=std::hypot(eye.x-col.east,eye.y-col.north);
        if (dist>620) continue;
        const float alpha=.33f*std::min(1.f,(620-dist)/260);
        const float width=std::max(.04f,dist*.0013f);
        for (int i=0;i<96;++i) {
            auto ring=[&](int j,float h) {
                float angle=j*(2*std::numbers::pi_v<float>/96);
                return V{float(col.east)+radius*std::cos(angle),float(col.north)+radius*std::sin(angle),h};
            };
            for (int h=40;h<=720;h+=40) {
                if (i%2==0) segment(ring(i,h),ring(i+1,h),width,4,alpha,alpha);
                if (i%12==0) segment(ring(i,h),ring(i,h+40),width,4,alpha*.45f,alpha*.45f);
            }
        }
    }
}
} // namespace albatross::model
