#include "listener.hpp"
#include "environment.hpp"
#include <algorithm>
#include <complex>
#include <numbers>

namespace albatross::panel {
namespace {
constexpr Color colors[]{rgb(0xffaf63),cyan,ghost};
constexpr int hop=8;
Color heat(float amplitude) {
    constexpr Color ramp[]{rgb(0x0b121f),rgb(0x162643),rgb(0x235d87),rgb(0x2fabbb),
                           rgb(0x8be4c2),rgb(0xffce68),rgb(0xff8745),rgb(0xffefe3)};
    float v=std::clamp((20*std::log10(std::max(1e-6f,amplitude))+76)*7/65,0.f,7.f);
    int i=std::min(6,int(v));
    Color result=0xff000000;
    for (int b=0;b<24;b+=8)
        result|=unsigned(std::lerp(float((ramp[i]>>b)&255),float((ramp[i+1]>>b)&255),v-i))<<b;
    return result;
}
}
// Hann-windowed FFT of received samples, one column per 40 ms.
// Average four successive samples before decimation to 12 kHz.
void Listener::analyse() {
    auto& image=images[selected];
    if (!image.empty()) return;
    const auto& mic=post.mics[selected];
    constexpr int n=512;
    using C=std::complex<float>;
    std::array<C,n> data,roots;
    std::array<float,n> window;
    for (int i=0;i<n;++i) {
        roots[i]=std::polar(1.f,-2*std::numbers::pi_v<float>*i/n);
        window[i]=.5f-.5f*roots[i].real();
    }
    image.resize(mic.peaks.size()/hop+1);
    for (size_t t=0;t<image.size();++t) {
        for (int i=0,j=0;i<n;++i) {
            double at=double(t*hop*ListeningPost::block)+4*(i-n/2);
            float sum=0;
            for (int k=0;k<4;++k) sum+=mic.sample(at+k);
            data[j]=C(sum*.25f*window[i],0);
            int bit=n/2;
            while (bit && (j&bit)) { j^=bit; bit>>=1; }
            j|=bit;
        }
        for (int len=2;len<=n;len*=2)
            for (int i=0;i<n;i+=len) for (int j=0;j<len/2;++j) {
                auto a=data[i+j], b=data[i+j+len/2]*roots[j*n/len];
                data[i+j]=a+b;
                data[i+j+len/2]=a-b;
            }
        for (int i=0;i<bins;++i) image[t][i]=heat(std::abs(data[i])*4/n);
    }
}
size_t Listener::arrival() const {
    return post.cutoff ? size_t(std::ceil(post.mics[selected].arrivals[post.cutoff].time*hz)) : 0;
}
void Listener::start(Session& f) {
    guess=0;
    f.seek(post.cutoff>4*hz?post.cutoff-4*hz:0);
    blind=true;
    f.paused=false;
}
void Listener::mark(Session& f) {
    guess=f.index();
    blind=false;
    f.paused=true;
}
void Listener::chart(const Canvas& c,Rect r,Session& f) {
    c.card(r);
    const auto& mic=post.mics[selected];
    const auto count=mic.peaks.size();
    float left=r.x+72,right=r.right()-23,top=r.y+59,base=r.bottom()-31;
    const size_t width=std::min<size_t>(count,12*hz);
    size_t first=std::min(count-width,f.index()>width/2?f.index()-width/2:0);
    auto x=[&](double tick){return float(left+(right-left)*(tick-first)/width);};
    c.icon(Icon::wave,r.x+29,r.y+28,20,orange);
    c.title(r.x+50,r.y+28,spectrum?"Received spectrum":"Microphone signals",18);
    c.num(r.x+263,r.y+28,spectrum?std::format("M{}   /   Hz",selected+1):"PEAK   /   5 ms",14,muted);
    if (post.cutoff) {
        c.dot(r.right()-449,r.y+28,4,orange);
        c.text(r.right()-437,r.y+28,"Power cut",15,label);
        c.dot(r.right()-326,r.y+28,4,colors[selected]);
        c.text(r.right()-314,r.y+28,"Arrival",15,label);
    }
    if (button(c,{r.right()-187,r.y+10,171,36},"Signal view",Icon::chart,
               spectrum?"Waveforms":"Spectrum",Style::filled,true,"P    Switch signal views")) spectrum=!spectrum;
    if (spectrum) {
        analyse();
        const auto& image=images[selected];
        const float h=(base-top)/bins;
        c.clip({left,top,right-left,base-top});
        for (size_t j=first/hop;j<image.size() && j*hop<=first+width+hop;++j) {
            float a=x(double(j*hop)-hop/2), b=j+1==image.size()?right:x(double(j*hop)+hop/2);
            for (int k=0;k<bins;++k)
                c.box({a,base-(k+1)*h,b-a,h},image[j][k]);
        }
        c.unclip();
        for (int i=0;i<=1200;i+=300) {
            float y=base-i*h*512/12000.f;
            c.num(left-10,y,std::to_string(i),13,muted,1);
            c.line(left,y,right,y,rgb(0xb4cce0,28));
        }
    } else {
        for (int i=0;i<3;++i) {
            float y=top+(i+.5f)*(base-top)/3;
            c.num(left-16,y,std::format("M{}",i+1),16,colors[i],1);
            c.line(left,y,right,y,raised);
            for (size_t j=first;j<first+width;++j) {
                float v=std::min(.15f,post.mics[i].peaks[j]*.5f)*(base-top);
                c.line(x(j),y-v,x(j),y+v,colors[i],1);
            }
            if (post.cutoff) {
                float a=x(post.mics[i].arrivals[post.cutoff].time*hz);
                if (a>=left && a<=right) c.line(a,y-(base-top)/6,a,y+(base-top)/6,ink,2);
            }
        }
    }
    auto marker=[&](double tick,Color color) {
        float a=x(tick);
        if (a<left || a>right) return;
        c.line(a,top-5,a,base,color,1.8);
        c.dot(a,top-5,3.8,color);
    };
    if (post.cutoff) {
        marker(post.cutoff,orange);
        marker(mic.arrivals[post.cutoff].time*hz,colors[selected]);
    }
    marker(f.index(),ink);
    for (int i=0;i<=6;++i) {
        auto t=first+width*i/6;
        c.num(x(t),base+15,std::format("{:.2f}s",t*dt),13,muted,i==0?0:i==6?1:.5f);
    }
    Rect plot{left,top,right-left,base-top};
    auto hit=target(c,plot,"Listen seek");
    if (hit.over) {
        auto t=size_t(std::lround(first+width*std::clamp((ImGui::GetMousePos().x/c.k-left)/plot.w,0.f,1.f)));
        if (hit.click) f.seek(t);
        const auto rx=mic.at(t*dt);
        if (rx.valid) ImGui::SetTooltip("Heard %.3f s    /    Sent %.3f s",t*dt,rx.emitted);
        else ImGui::SetTooltip("Waiting for the first signal");
    }
    hit.focus(c,plot);
}
void Listener::array(const Canvas& c,Rect r,Session& f,unsigned aerial) {
    c.card(r);
    const auto& t=f.frame().truth;
    const double now=f.index()*dt;
    float left=r.x+18,right=r.right()-18;
    c.icon(Icon::map,left+10,r.y+28,20,orange);
    c.title(left+31,r.y+28,"Ground stations",19);
    c.num(right,r.y+28,"NORTH UP",14,muted,1);
    Rect map{left,r.y+55,right-left,r.h-452};
    float scale=map.w/2600;
    auto x=[&](double e){return float(map.cx()+(e-80)*scale);};
    auto y=[&](double n){return float(map.cy()-(n+100)*scale);};
    c.clip(map);
    c.d->AddImage(ImTextureID(aerial),c.p(x(-3073.15),y(3073.15)),c.p(x(3073.15),y(-3073.15)));
    c.box(map,rgb(0x051322,135));
    if (post.cutoff) {
        const auto& origin=f.tape().rows[post.cutoff-1].frame.truth;
        double age=now-post.cutoff*dt;
        if (age>=0) {
            const float ox=x(berlin::east(origin)),oy=y(berlin::north(origin));
            c.ring(ox,oy,5,orange,2);
            double radius=std::pow(age*post.c,2)-std::pow(origin.altitude_m-53,2);
            if (radius>0) c.ring(ox+scale*post.eastWind*age,oy-scale*post.northWind*age,
                                  std::sqrt(radius)*scale,amber,2);
        }
    }
    for (size_t j=10;j<=f.index();j+=10) {
        auto& rows=f.tape().rows;
        auto& a=rows[j-10].frame.truth; auto& b=rows[j-1].frame.truth;
        c.line(x(berlin::east(a)),y(berlin::north(a)),x(berlin::east(b)),y(berlin::north(b)),ink,1.5);
    }
    c.dot(x(berlin::east(t)),y(berlin::north(t)),5,ink);
    for (int i=0;i<3;++i) {
        auto& s=post.mics[i].site;
        float a=x(s.east),b=y(s.north);
        c.dot(a,b,6,background);
        c.dot(a,b,3.8,colors[i]);
        if (i==selected) c.ring(a,b,10,colors[i]);
        c.box({a-18,b+13,36,21},glass,5);
        c.num(a,b+23,std::format("M{}",i+1),14,colors[i],.5f);
    }
    c.unclip();
    float y0=map.bottom()+24;
    c.num(left,y0,"STATION",14,muted);
    c.num(right-114,y0,post.cutoff?"DELAY":"RANGE",14,muted,1);
    c.num(right,y0,post.cutoff?"ARRIVAL":"SHIFT",14,muted,1);
    for (int i=0;i<3;++i) {
        auto& m=post.mics[i];
        Rect row{left-6,y0+16+51*i,right-left+12,47};
        auto hit=target(c,row,m.site.name,true,"Select camera and microphone");
        if (hit.click) {selected=i; guess=0;}
        if (selected==i || hit.over) c.box(row,hit.over?hover:soft,6);
        if (selected==i) c.box({row.x,row.y+6,3,row.h-12},colors[i],2);
        c.num(left+7,row.cy(),std::format("M{}",i+1),15,colors[i]);
        c.text(left+41,row.cy(),m.site.name,16,ink);
        if (post.cutoff) {
            double arrival=m.arrivals[post.cutoff].time;
            c.num(right-114,row.cy(),std::format("+{:.3f}s",arrival-post.cutoff*dt),15,label,1);
            c.num(right-3,row.cy(),std::format("{:.3f}s",arrival),16,now>=arrival?good:colors[i],1);
        } else {
            auto a=m.at(now);
            c.num(right-114,row.cy(),a.valid?std::format("{:.0f} m",a.range):"—",15,label,1);
            c.num(right-3,row.cy(),a.valid?std::format("{:+.1f}%",100*(a.ratio-1)):"—",16,colors[i],1);
        }
        hit.focus(c,row);
    }
    c.line(left,y0+182,right,y0+182,edge);
    const auto& m=post.mics[selected];
    auto rx=m.at(now);
    c.num(left,y0+207,"EMITTED",14,muted);
    c.num(right,y0+207,"DOPPLER",14,muted,1);
    c.num(left,y0+235,rx.valid?std::format("{:.3f} s",rx.emitted):"Waiting",22,ink);
    c.num(right,y0+235,rx.valid?std::format("{:+.2f} %",100*(rx.ratio-1)):"—",22,colors[selected],1);
    if (button(c,{left,y0+263,164,37},"Emission",Icon::rewind,"Power cut",Style::filled,post.cutoff,
               post.cutoff?"J    Jump to the end of the last powered interval":"No battery cutoff recorded"))
        f.seek(post.cutoff);
    if (button(c,{right-164,y0+263,164,37},"Reception",Icon::step,"Arrival",Style::filled,
               arrival() && arrival()<=f.tape().rows.size(),"K    First tick at or after arrival")) f.seek(arrival());
    if (guess) c.num(left,y0+331,std::format("MARK   {:+.0f} ms",1000*(guess*dt-m.arrivals[post.cutoff].time)),15,amber);
    else c.num(left,y0+331,post.eastWind?"5.2 E  1.4 N  m/s":"343 m/s",15,muted);
    if (button(c,{right-164,y0+313,164,36},"Acoustic wind",Icon::wind,
               post.eastWind?"Wind on":"Still air",Style::filled,true,
               "Switch sound propagation only. The recorded flight stays fixed.")) {
        f.paused=true;
        guess=0;
        post=ListeningPost(f.tape(),!post.eastWind,true);
        for (auto& image:images) image.clear();
    }
}
void Listener::draw(const Canvas& c,Session& f,const Scenery& scene,bool audible) {
    if (locating) { locationPanel(c,f,scene.aerial()); return; }
    if (blind) {
        c.title(c.w/2,c.h/2-65,"Listen for the motor cutoff",28,ink,.5);
        c.text(c.w/2,c.h/2-14,"The propeller will keep turning.",18,label,.5);
        c.num(c.w/2,c.h/2+56,"SPACE   Mark what you hear       ESC   Cancel",17,cyan,.5);
        return;
    }
    Rect r=clean?Rect{0,0,c.w,c.h}:Rect{18,84,c.w-435,c.h-500};
    if (!clean) {
        array(c,{c.w-395,84,377,c.h-218},f,scene.aerial());
        chart(c,{18,c.h-400,r.w,266},f);
    }
    const auto& mic=post.mics[selected];
    const auto& io=ImGui::GetIO();
    Rect area{r.x,r.y+55,r.w,r.h-55};
    auto hit=target(c,area,"Zoom lens",true,"Wheel to zoom   /   R to reset   /   C for clean feed");
    if (hit.over && io.MouseWheel) zoom=std::clamp(zoom*std::pow(.91f,io.MouseWheel),.55f,8.f);
    float kx=c.k*io.DisplayFramebufferScale.x,ky=c.k*io.DisplayFramebufferScale.y;
    scene.flyby(f.frame(),nullptr,View{.distance=zoom,.station=&mic.site},
                std::round(r.x*kx),std::round((c.h-r.bottom())*ky),std::round(r.w*kx),std::round(r.h*ky));
    if (clean) return;
    c.clip(r);
    c.gradient({r.x,r.y,r.w,106},rgb(0x070b12,224),0);
    c.gradient({r.x,r.bottom()-114,r.w,114},0,rgb(0x070b12,235));
    c.icon(Icon::camera,r.x+27,r.y+29,20,orange);
    c.title(r.x+48,r.y+29,std::format("Listening post   /   M{}   {}",selected+1,mic.site.name),20);
    const auto now=f.index()*dt;
    const auto rx=mic.at(now);
    const auto& p=f.frame().power;
    bool cut=post.cutoff && f.index()>=post.cutoff;
    bool pending=cut && f.index()<arrival();
    float width=std::min(r.w*.31f,r.h*.54f/zoom);
    for (int i:{-1,1}) for (int j:{-1,1}) {
        float x=r.cx()+i*width,y=r.y+r.h*.53f+j*std::min(width*.7f,r.h*.285f);
        c.line(x,y,x-17*i,y,rgb(0xe4f6ff,140),1.5);
        c.line(x,y,x,y-17*j,rgb(0xe4f6ff,140),1.5);
    }
    if (pending) {
        double start=post.cutoff*dt, end=mic.arrivals[post.cutoff].time;
        const float x=r.right()-205,y=r.bottom()-87;
        c.num(x,y-14,std::format("ETA   {:.3f} s",end-now),16,ink);
        c.box({x,y,165,3},raised);
        c.box({x,y,165*float((now-start)/(end-start)),3},amber);
    }
    auto labelAt=[&](int i,const char* name,std::string value,Color color) {
        float x=r.x+22+i*r.w/4;
        c.num(x,r.bottom()-55,name,14,label);
        c.num(x,r.bottom()-28,value,21,color);
    };
    labelAt(0,"CAMERA TIME",stamp(f.index()),ink);
    labelAt(1,p.electric?"MOTOR":"ENGINE",cut?"POWER CUT":p.electric?std::format("{:.1f} kW",p.shaft_w/1000):
            std::format("{:.0f}% throttle",100*f.frame().applied.throttle),cut?amber:ink);
    labelAt(2,"PROPELLER",std::format("{:.0f} RPM",p.rpm),ink);
    labelAt(3,"MICROPHONE",pending?"IN TRANSIT":cut?"CUT ARRIVED":rx.valid?"RECEIVING":"WAITING",pending?amber:colors[selected]);
    if (button(c,{r.right()-326,r.y+11,122,36},"Locate source",Icon::pin,"Locate",Style::glass,
               true,"X    Estimate the power cut from five microphones")) locate(f);
    if (button(c,{r.right()-194,r.y+11,132,36},"Blind listen",Icon::wave,"Blind test",Style::glass,
               audible && arrival() && arrival()<=f.tape().rows.size(),
               !audible?"Enable audio at 1x speed":(!arrival() || arrival()>f.tape().rows.size())?
               "No cutoff arrival in this recording":"Listen without timing cues. Press Space to mark the cutoff.")) start(f);
    if (button(c,{r.right()-53,r.y+11,37,36},"Clean lens",Icon::maximize,"",Style::glass,true,"C    Clean feed")) clean=true;
    c.unclip();
    hit.focus(c,area);
}
} // namespace albatross::panel
