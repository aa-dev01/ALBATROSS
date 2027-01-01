// Open-loop numerical comparison. Keep the receiver's actual edge timing
// identical across both methods and all fixed JSBSim integration periods.
#include <albatross/tern_outputs.hpp>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
constexpr int stop=120000;
constexpr double power=.3*TERN_motor_w, slew=1.25*TERN_motor_w;
struct Trial {
    int cut, enable;
    // The restart ramp cannot reach its 30% target by the end of this study.
    double energy(int us) const {
        const double elapsed=std::max(0,us-enable)*1e-6;
        return power*std::min(us,cut)*1e-6+.5*slew*elapsed*elapsed;
    }
    double endpoint(int us) const {
        return us<=cut ? power : slew*std::max(0,us-enable)*1e-6;
    }
};

struct Event { int us; unsigned channel; bool high; };
std::vector<Event> events(Trial trial) {
    std::vector<Event> edges;
    // The right surface misses two pulses. The next complete set restores
    // valid widths. Only a separate, later enable can restore shaft power.
    for (int frame=1;frame<=5;++frame) {
        const int end=frame*20000+trial.cut-65000;
        for (unsigned c=0;c<5;++c) {
            if (c==2 && (frame==2 || frame==3)) continue;
            const int width=c==4 ? 1300 : 1500;
            edges.push_back({end-width,c,true});
            edges.push_back({end,c,false});
        }
    }
    edges.push_back({trial.enable,5,true});
    std::stable_sort(edges.begin(),edges.end(),[](auto a,auto b){return a.us<b.us;});
    return edges;
}

void check(bool valid,const char* message) {
    if (!valid) throw std::runtime_error(message);
}
struct Result {
    double shaft{}, impulse{}, rollImpulse{}, rpm{}, amps{};
};

Result integrate(Trial trial,int dt,bool mean) {
    albatross::Outputs receiver(true);
    albatross::Dynamics model(dt*1e-6,albatross::Dynamics::Model::tern);
    const auto edges=events(trial);
    auto next=edges.begin();
    Result r;
    for (int end=dt;end<=stop;end+=dt) {
        while (next!=edges.end() && next->us<end) {
            receiver.until(next->us);
            if (next->channel==5) {
                check(!receiver.armed() && receiver.enable(),"Restart interlock");
            } else {
                check(receiver.edge(next->channel,next->high),"Unexpected pulse rejection");
            }
            ++next;
        }
        receiver.until(end,false);
        auto u=receiver.actual().controls();
        check(std::abs(u.throttle*TERN_motor_w-trial.endpoint(end))<1e-9,"ESC timing changed");
        // Split the integral at physical events. Never shorten a JSBSim
        // time step or change the commands seen by the receiver.
        if (mean) u.throttle=(trial.energy(end)-trial.energy(end-dt))/(dt*1e-6*TERN_motor_w);
        model.step(u);
        const double watts=model.motorWatts();
        check(std::abs(watts-u.throttle*TERN_motor_w)<1e-9,"Shaft power mismatch");
        r.shaft+=watts*dt*1e-6;
        r.impulse+=model.thrustN()*dt*1e-6;
        r.rollImpulse+=model.propulsionRollNm()*dt*1e-6;
        if (end==100000) r.amps=(watts/TERN_efficiency+TERN_hotel_w)/TERN_nominal_v;
    }
    r.rpm=model.rpm();
    check(next==edges.end() && std::isfinite(r.impulse) && std::isfinite(r.rollImpulse) &&
          std::isfinite(r.rpm) && r.amps>0,"Invalid final state");
    if (mean) check(std::abs(r.shaft-trial.energy(stop))<1e-8,"Mean lost shaft energy");
    return r;
}
}

int main() try {
    std::cout << "cut_us,enable_us,step_us,method,shaft_j,thrust_ns,roll_nms,rpm,amps_at_100ms\n"
              << std::fixed << std::setprecision(9);
    for (Trial trial: {Trial{65000,85000}, {69999,85000}, {65000,89999}, {69999,89999}, {67500,87500}}) {
        for (int dt:{5000,1000,250,50,10,1}) {
            for (bool mean:{false,true}) {
                const auto r=integrate(trial,dt,mean);
                std::cout << trial.cut << ',' << trial.enable << ',' << dt << ','
                          << (mean ? "mean" : "end") << ',' << r.shaft << ',' << r.impulse << ','
                          << r.rollImpulse << ',' << r.rpm << ',' << r.amps << '\n';
            }
        }
    }
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
