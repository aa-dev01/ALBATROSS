#include "acoustics.hpp"
#include "environment.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <ostream>
#include <stdexcept>

namespace albatross {
namespace {
// One shared, phase-continuous source. Synthesize in emission time, before
// applying the independent propagation history of each listening position.
std::vector<float> emit(const Tape& tape, double startRPM) {
    std::vector<float> out;
    out.reserve(tape.rows.size()*ListeningPost::block+1);
    double phase=0, rumble=0, breath=0, rpm=startRPM;
    uint32_t bits=0xf5237ab1;
    for (const auto& row:tape.rows) {
        const auto& p=row.frame.power;
        const double load=p.electric?p.shaft_w/p.ratedWatts():row.frame.applied.throttle;
        double next=std::clamp(p.rpm,0.,6000.);
        for (int j=0;j<ListeningPost::block;++j) {
            double speed=std::lerp(rpm,next,(j+.5)/ListeningPost::block);
            bits^=bits<<13; bits^=bits>>17; bits^=bits<<5;
            breath+=.085*(bits*0x1p-31-1.-breath);
            rumble+=.028*(breath-rumble);
            const auto s=std::sin(phase);
            double prop=(.50*std::sin(2*phase)+.23*std::sin(4*phase+.3*s)+
                .13*std::sin(6*phase)+.19*breath+.21*rumble)*(.29+.71*load);
            double motor=p.electric ? .25*std::sin(14*phase)+.09*std::sin(28*phase) :
                                      .31*std::sin(4*phase+.6*s)+.15*std::sin(phase);
            out.push_back(float(std::min(1.,speed/950.)*(prop+load*motor)));
            phase+=speed*(2*std::numbers::pi/(60*Sound::rate));
            if (phase>=2*std::numbers::pi) phase-=2*std::numbers::pi;
        }
        rpm=next;
    }
    out.push_back(0);
    return out;
}
}
double ListeningPost::travel(double east,double north,double up,double we,double wn) {
    // Solve |receiver - emitter - wind * delay| = c * delay.
    double k=c*c-we*we-wn*wn;
    if (!(k>0)) throw std::invalid_argument("Propagation requires subsonic wind");
    double dot=east*we+north*wn;
    return (std::sqrt(dot*dot+k*(east*east+north*north+up*up))-dot)/k;
}
std::array<Station,5> ListeningPost::sites() {
    std::array<Station,5> sites{{{"West",-850,-60},{"Infield",60,-340},{"East",1120,60},
                                 {"North",310,740},{"South",-240,-955}}};
    for (auto& s:sites) s.altitude=berlin::surface(s.east,s.north)+3;
    return sites;
}
ListeningPost::ListeningPost(const Tape& tape,bool drift,bool extended):mics(extended?5:3) {
    auto n=tape.rows.size();
    if (!n) throw std::invalid_argument("Listening post needs a recorded flight");
    if (drift) { eastWind=5.2; northWind=1.4; }
    World initial(tape.seed,tape.drive,tape.frontMetres);
    auto source=emit(tape,initial.frame().power.rpm);
    for (size_t t=1;t<n;++t) {
        const auto& p=tape.rows[t-1].frame.power;
        if (p.electric && p.charge==0 && p.shaft_w>0 && tape.rows[t].frame.power.shaft_w==0) {
            cutoff=t;
            break;
        }
    }
    const auto layout=sites();
    for (size_t i=0;i<mics.size();++i) {
        auto& m=mics[i];
        m.site=layout[i];
        auto& s=m.site;
        m.arrivals.reserve(n+1);
        m.samples.resize(n*block);
        m.peaks.resize(n);
        size_t cursor=0;
        for (size_t t=0;t<=n;++t) {
            const auto& f=t?tape.rows[t-1].frame:initial.frame();
            double e=s.east-berlin::east(f.truth), a=s.north-berlin::north(f.truth);
            double z=s.altitude-f.truth.altitude_m;
            double arrival=t*dt+travel(e,a,z,eastWind,northWind);
            double range=std::hypot(e,a,z);
            m.arrivals.push_back({arrival,range});
            if (!t) {
                cursor=size_t(std::ceil(arrival*Sound::rate));
                continue;
            }
            auto prev=m.arrivals[t-1];
            if (!(arrival>prev.time)) throw std::runtime_error("Nonmonotonic acoustic arrival");
            // Invert the emission-to-reception map on this 5 ms interval.
            // Varying time of flight produces the pitch shift exactly once.
            while (cursor<m.samples.size() && cursor<arrival*Sound::rate) {
                double u=std::clamp((double(cursor)/Sound::rate-prev.time)/(arrival-prev.time),0.,1.);
                double k=u*block;
                size_t j=std::min(size_t(k),size_t(block-1));
                size_t i=(t-1)*block+j;
                double raw=std::lerp(double(source[i]),double(source[i+1]),k-j);
                double r=std::lerp(prev.range,range,u);
                float v=float(raw*std::min(.82,206./std::max(1.,r)));
                m.samples[cursor]=v;
                m.peaks[cursor/block]=std::max(m.peaks[cursor/block],std::abs(v));
                ++cursor;
            }
        }
    }
}
Reception Microphone::at(double time) const {
    auto p=std::upper_bound(arrivals.begin(),arrivals.end(),time,
        [](double x,Knot a){return x<a.time;});
    if (p==arrivals.begin() || p==arrivals.end()) return {};
    auto before=p-1;
    double duration=p->time-before->time;
    double u=(time-before->time)/duration;
    return {((before-arrivals.begin())+u)*dt,std::lerp(before->range,p->range,u),dt/duration,true};
}
float Microphone::sample(double index) const {
    if (!(index>=0 && index<samples.size())) return 0;
    size_t i=size_t(index);
    return std::lerp(samples[i],i+1<samples.size()?samples[i+1]:0.f,float(index-i));
}
void ListeningPost::report(std::ostream& out) const {
    out<<"station,emission_tick,range_m,delay_s,arrival_s,doppler_ratio\n";
    out.precision(12);
    for (const auto& mic:mics) for (size_t t=0;t+1<mic.arrivals.size();++t) {
        auto a=mic.arrivals[t];
        out<<mic.site.name<<','<<t<<','<<a.range<<','<<a.time-t*dt<<','<<a.time<<','
           <<dt/(mic.arrivals[t+1].time-a.time)<<'\n';
    }
    if (!out.flush()) throw std::runtime_error("Cannot write listening report");
}
} // namespace albatross
