// Fixed open-loop numerical experiment. Never supplies a command to the aircraft.
#include <albatross/dynamics.hpp>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace {
struct Result { double rpm, joules; };

// Recreate the 270 W to 0 W step in isolation. Keep dt constant throughout
// each integration so that multistep history never crosses a change in dt.
Result integrate(int dt, int cut, bool average) {
    albatross::Dynamics model(dt/1e6,albatross::Dynamics::Model::tern);
    double joules=0;
    for (int end=dt; end<=70000; end+=dt) {
        const int occupied=std::clamp(cut-(end-dt),0,dt);
        const double fraction=average ? double(occupied)/dt : double(occupied==dt);
        model.step({0,0,0,.3*fraction});
        joules+=model.motorWatts()*dt/1e6;
    }
    const double ideal=270.*(average ? cut : cut/dt*dt)/1e6;
    if (!std::isfinite(model.rpm()) || !(std::abs(joules-ideal)<1e-8))
        throw std::runtime_error("Abrupt cut energy mismatch");
    return {model.rpm(),joules};
}
}

int main() try {
    std::cout << "step_us,cut_us,end_sample_j,mean_j,end_sample_rpm,mean_rpm\n"
              << std::fixed << std::setprecision(7);
    double control=0;
    for (int cut:{65000,69999}) {
        Result coarse{},coarseMean{};
        for (int dt:{5000,1000,250,50,10,1}) {
            const auto endpoint=integrate(dt,cut,false);
            const auto mean=cut%dt ? integrate(dt,cut,true) : endpoint;
            if (dt==5000) {
                coarse=endpoint;
                coarseMean=mean;
                if (cut==65000) control=endpoint.rpm;
                else if (endpoint.rpm!=control) throw std::runtime_error("Endpoint control changed");
            }
            if (dt==1) {
                const double error=std::abs(coarse.rpm-endpoint.rpm);
                const double meanError=std::abs(coarseMean.rpm-endpoint.rpm);
                // Regression ranges for this particular model and 70 ms experiment.
                if (meanError>=.25 || (cut==69999 && !(error>18 && error<19)))
                    throw std::runtime_error("Review cut timing sensitivity");
            }
            std::cout << dt << ',' << cut << ',' << endpoint.joules << ',' << mean.joules
                      << ',' << endpoint.rpm << ',' << mean.rpm << '\n';
        }
    }
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
