#include "iron.hpp"
#include "environment.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <ostream>
#include <stdexcept>

namespace albatross::iron {
namespace {
// Separate counters keep a switched failure from advancing another stream.
double noise(uint64_t seed,size_t tick,int lane) {
    uint64_t z=(seed^0x7358feceb42104b9ULL)+(tick*32+lane)*0x9e3779b97f4a7c15ULL;
    z=(z^(z>>30))*0xbf58476d1ce4e5b9ULL;
    z=(z^(z>>27))*0x94d049bb133111ebULL;
    return double((z^(z>>31))>>11)*0x1p-52-1;
}
double quant(double value,double step) { return std::round(value/step)*step; }
struct Lines {
    double total,ambient,baro;
    void update(const InstrumentSource& s,bool blocked,bool leak) {
        auto advance=[](double& v,double input,double tau){v+=(input-v)*(-std::expm1(-dt/tau));};
        if (!blocked) advance(total,s.totalPa,.08);
        advance(ambient,s.staticPa,.035);
        advance(baro,s.staticPa+(leak?165.:0.),leak?.55:.12);
    }
};
// A separate supply under the same recorded throttle and RPM. No mechanical
// feedback into JSBSim. Use the existing pack law and charge limit exactly.
struct DriveTest {
    Power power{};
    double temp=20;
    explicit DriveTest(Drive drive) { power.start(drive); }
    std::array<Values,2> step(const Frame& f,bool load,bool loss) {
        double auxiliary=load?12000.:0.;
        power.supply(f.applied.throttle+auxiliary*.91/Power::rating);
        double input=power.volts*power.amps;
        double motor=std::max(0.,input-auxiliary);
        double shaft=motor*(loss?.68:.91);
        temp+=(.13*power.amps*power.amps-30.*(temp-20.))*dt/24000.;
        double omega=f.power.rpm*std::numbers::pi/30.;
        return {Values{power.volts,power.amps,temp},
                Values{shaft/1000.,omega>1e-6?shaft/omega:0.,(motor-shaft)/1000.}};
    }
};
}
Rack::Rack(const Tape& tape,unsigned enabled,std::array<size_t,Count> starts):begin(starts),mask(enabled) {
    if (tape.drive==Drive::tern) throw std::invalid_argument("Iron Bird requires the Cub pack and test equipment");
    if (tape.rows.empty() || enabled>=(1u<<Count)) throw std::invalid_argument("Invalid Iron Bird experiment");
    for (auto tick:begin) if (!tick || tick>SIZE_MAX-length)
        throw std::invalid_argument("Invalid Iron Bird start tick");
    rebuild(tape);
}
void Rack::rebuild(const Tape& tape) {
    rows.assign(tape.rows.size()+1,{});
    const auto& initial=tape.rows.front().frame.instruments;
    Lines line{initial.totalPa,initial.staticPa,initial.staticPa};
    DriveTest clean(tape.drive),test(tape.drive);
    std::array<Row,32> queue{};
    double servo=0,phase=0;
    size_t totalTick=1;
    for (size_t t=1;t<rows.size();++t) {
        auto& row=rows[t];
        const auto& e=tape.rows[t-1];
        const auto& f=e.frame;
        const auto& s=f.instruments;
        const auto& p=f.truth;
        auto jitter=[&](int lane){return noise(tape.seed,t,lane);};
        auto on=[&](int i){return active(i,t);};
        line.update(s,on(Pitot),on(Static));
        if (!on(Pitot)) totalTick=t;
        phase=std::fmod(phase+f.power.rpm*std::numbers::pi/30*dt,2*std::numbers::pi);
        double target=std::clamp(e.input.command.roll,-1.,1.);
        if (t>3) {
            double delayed=tape.rows[t-4].input.command.roll;
            double dead=std::clamp(servo,delayed-.012,delayed+.012);
            if (!on(Servo)) servo+=std::clamp(dead-servo,-2.5*dt,2.5*dt);
        }
        // Every sample explicitly carries acquisition and physical origin.
        // A dropped fix preserves the old sample time and clears validity.
        auto send=[&](int id,Values ref,Values output,size_t origin) {
            auto& dst=row[id];
            auto desc=devices[id];
            dst=rows[t-1][id];
            if (t%desc.period==0)
                queue[t%queue.size()][id]={ref,output,t,origin,true,!(id==GNSS && on(GNSS)),on(id)};
            if (t>desc.delay && (t-desc.delay)%desc.period==0) {
                const auto& packet=queue[(t-desc.delay)%queue.size()][id];
                if (packet.valid) dst=packet;
                else {dst.valid=false; dst.fault=true;}
            }
            dst.reference=ref;
        };
        double total=quant(line.total+jitter(0)*.35,.25);
        double ambient=quant(line.ambient+jitter(1)*.25,.25);
        send(Pitot,{s.totalPa-s.staticPa,s.totalPa,s.staticPa},{total-ambient,total,ambient},totalTick);
        double pressure=quant(line.baro+.6*jitter(2)+.04*t*dt,.25);
        send(Static,{s.staticPa,0,0},{pressure,pressure-s.staticPa,on(Static)?165.:0.},t);
        constexpr double degrees=180/std::numbers::pi;
        double bias=on(Gyro)?1.2*(t-begin[Gyro]+1)*dt:0.;
        send(Gyro,{degrees*p.p_rad_s,degrees*p.q_rad_s,degrees*p.r_rad_s},
             {quant(degrees*p.p_rad_s+.08+.12*jitter(3)+bias,.01),
              quant(degrees*p.q_rad_s-.04+.12*jitter(4),.01),
              quant(degrees*p.r_rad_s+.05+.12*jitter(5),.01)},t);
        double shake=on(Accel)?2.4*std::sin(2*phase):0.;
        send(Accel,{s.down,s.forward,s.right},
             {quant(s.down+.05*jitter(6)+shake,.005),quant(s.forward+.05*jitter(7),.005),
              quant(s.right+.05*jitter(8),.005)},t);
        double x=berlin::east(p),y=berlin::north(p);
        send(GNSS,{x,y,p.altitude_m},{quant(x+1.4*jitter(9),.1),quant(y+1.4*jitter(10),.1),
             quant(p.altitude_m+2.6*jitter(11),.1)},t);
        send(Servo,{100*f.applied.roll,100*target,100*(target-f.applied.roll)},
             {100*servo,100*target,100*(target-servo)},t);
        if (f.power.electric) {
            auto reference=clean.step(f,false,false);
            auto actual=test.step(f,on(Pack),on(Motor));
            send(Pack,reference[0],actual[0],t);
            send(Motor,reference[1],actual[1],t);
        }
    }
}
void Rack::report(std::ostream& out) const {
    out<<"tick,device,injection,available,valid,affected,sampled,origin,ref0,ref1,ref2,value0,value1,value2,mask,begin_tick\n";
    out.precision(17);
    for (size_t t=1;t<rows.size();++t) for (int d=0;d<Count;++d) {
        auto& r=rows[t][d];
        out<<t<<','<<devices[d].name<<','<<active(d,t)<<','<<r.available<<','<<r.valid<<','<<r.fault
           <<','<<r.sampled<<','<<r.origin;
        for (auto v:r.reference) out<<','<<v;
        for (auto v:r.value) out<<','<<v;
        out<<','<<mask<<','<<begin[d]<<'\n';
    }
    if (!out.flush()) throw std::runtime_error("Cannot write Iron Bird report");
}
} // namespace albatross::iron
