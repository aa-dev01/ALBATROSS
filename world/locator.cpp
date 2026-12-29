#include "locator.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace albatross::locator {
namespace {
constexpr int rate=Sound::rate;
// Two adjacent 75 ms windows of first-difference energy. A rolling
// buffer lets the headless instrument scan arbitrarily long PCM files.
class Detector {
    static constexpr int n=rate*75/1000;
    std::array<double,2*n> history{};
    double previous{},before{},after{};
    size_t count{};
    Mark best{};
public:
    void push(double x) {
        double energy=(x-previous)*(x-previous);
        previous=x;
        auto& expired=history[count%(2*n)];
        double middle=history[(count+n)%(2*n)];
        before+=middle-expired;
        after+=energy-middle;
        expired=energy;
        ++count;
        if (count>=2*n && after>1e-6) {
            double ratio=before/after;
            if (ratio>best.contrast) best={double(count-n)/rate,ratio};
        }
    }
    Mark result() const { return best; }
};
using Point=std::array<double,3>;
using Sites=std::array<Station,5>;
Fix evaluate(const Sites& sites,const Marks& marks,Point p,double we,double wn) {
    Fix f{p[0],p[1],p[2]};
    for (int i=0;i<5;++i) {
        auto s=sites[i];
        double delay=ListeningPost::travel(s.east-p[0],s.north-p[1],s.altitude-p[2],we,wn);
        f.residual[i]=marks[i].time-delay;
        f.time+=f.residual[i]/5;
    }
    for (double& r:f.residual) { r-=f.time; f.rms+=r*r; }
    f.rms=std::sqrt(f.rms/5);
    return f;
}
// Solve the small damped normal equations by pivoted elimination.
Point step(const double (&jac)[5][3],const Fix& f,double damping) {
    double a[3][4]{};
    for (int i=0;i<3;++i) {
        a[i][i]=damping;
        for (int m=0;m<5;++m) {
            for (int j=0;j<3;++j) a[i][j]+=jac[m][i]*jac[m][j];
            a[i][3]-=jac[m][i]*f.residual[m];
        }
    }
    for (int i=0;i<3;++i) {
        int row=i;
        for (int j=i+1;j<3;++j) if (std::abs(a[j][i])>std::abs(a[row][i])) row=j;
        if (i!=row) std::swap(a[i],a[row]);
        double pivot=a[i][i];
        for (int j=i;j<4;++j) a[i][j]/=pivot;
        for (int j=0;j<3;++j) if (i!=j) {
            double k=a[j][i];
            for (int b=i;b<4;++b) a[j][b]-=k*a[i][b];
        }
    }
    return {a[0][3],a[1][3],a[2][3]};
}
}
Mark detect(std::span<const float> mono) {
    Detector d;
    for (float x:mono) d.push(std::lround(32767*std::clamp(x,-1.f,1.f))/32767.);
    return d.result();
}
Mark readWav(const std::filesystem::path& path) {
    static_assert(std::endian::native==std::endian::little);
    std::ifstream input(path,std::ios::binary);
    std::array<uint32_t,11> header{};
    auto bad=[&]{throw std::runtime_error("Need a complete ALBATROSS dual-mono WAV: "+path.string());};
    if (!input.read(reinterpret_cast<char*>(header.data()),44)) bad();
    auto size=header[10];
    const std::array<uint32_t,11> expected{0x46464952,36+size,0x45564157,0x20746d66,16,
                                          1|2<<16,rate,rate*4,4|16<<16,0x61746164,size};
    if (header!=expected || !size || size%4 || size>UINT32_MAX-36) bad();
    Detector d;
    std::array<int16_t,4096> pcm{};
    while (size) {
        unsigned bytes=std::min<unsigned>(size,sizeof pcm);
        if (!input.read(reinterpret_cast<char*>(pcm.data()),bytes)) bad();
        for (unsigned j=0;j<bytes/2;j+=2) {
            if (pcm[j]!=pcm[j+1]) bad();
            d.push(pcm[j]/32767.);
        }
        size-=bytes;
    }
    if (input.peek()!=EOF) bad();
    return d.result();
}
Fix solve(const Marks& marks,double we,double wn) {
    for (auto m:marks) if (!m.valid() || !std::isfinite(m.time)) return {};
    auto sites=ListeningPost::sites();
    // Fit above the array. Eliminate the emission time analytically at
    // every trial position, leaving only east, north and altitude.
    Point p{0,0,300};
    auto fit=[&](Point q){ return evaluate(sites,marks,q,we,wn); };
    Fix f=fit(p);
    double damping=1e-8;
    for (int k=0;k<60;++k) {
        double jac[5][3]{};
        for (int j=0;j<3;++j) {
            auto q=p;
            q[j]+=.01;
            auto next=fit(q);
            for (int i=0;i<5;++i) jac[i][j]=(next.residual[i]-f.residual[i])/.01;
        }
        auto delta=step(jac,f,damping);
        if (std::hypot(delta[0],delta[1],delta[2])<1e-6) break;
        Point q{p[0]+delta[0],p[1]+delta[1],std::max(60.,p[2]+delta[2])};
        auto next=fit(q);
        if (next.rms<f.rms) {
            f=next;
            p=q;
            damping=std::max(1e-14,damping*.25);
        } else damping*=8;
    }
    f.valid=f.rms<.010 && f.time>=0 && f.altitude>60 && f.altitude<1500 &&
            std::abs(f.east)<2500 && std::abs(f.north)<2500;
    return f;
}
void report(std::ostream& out,const Marks& marks,const Fix& f) {
    if (!f.valid) throw std::runtime_error("No consistent airborne cutoff in the five recordings");
    out<<std::setprecision(12)<<"east_m,north_m,altitude_m,emission_s,rms_s";
    for (int i=1;i<=5;++i) out<<",m"<<i<<"_s";
    out<<'\n'<<f.east<<','<<f.north<<','<<f.altitude<<','<<f.time<<','<<f.rms;
    for (auto m:marks) out<<','<<m.time;
    if (!(out<<'\n').flush()) throw std::runtime_error("Cannot write fix");
}
} // namespace albatross::locator
