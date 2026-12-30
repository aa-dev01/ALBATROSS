// Recorded open-loop inputs only. No estimator, trim, sensor feedback or board interface.
#include <albatross/dynamics.hpp>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

int main(int argc, char** argv) try {
    using namespace albatross;
    const bool stepped = argc == 3 && std::string_view(argv[2]) == "--step-sources";
    const bool sources = stepped || (argc == 3 && std::string_view(argv[2]) == "--sources");
    const std::string_view test = argc == 2 || sources ? argv[1] : "";
    if (test!="neutral" && test!="roll" && test!="pitch" && test!="yaw" && test!="cut")
        throw std::invalid_argument("tern-bench neutral|roll|pitch|yaw|cut [--sources|--step-sources]");
    constexpr double dt = .005;
    Dynamics aircraft(dt, Dynamics::Model::tern);
    if (std::abs(aircraft.spanMetres()-2.4) > 1e-5) throw std::runtime_error("Wrong airframe");
    Controls u{0,0,0,.3};
    double remaining = TERN_nominal_v * TERN_capacity_ah;
    std::cout << std::setprecision(15)
              << "tick,seconds,pitch,roll,yaw,throttle,agl_m,tas_mps,bank_rad,pitch_rad,heading_rad,"
                 "p_rad_s,q_rad_s,r_rad_s,rpm,thrust_n,shaft_w,remaining_wh,advance_ratio,prop_load_w";
    // Private instrument inputs. Never route the truth CSV to a board.
    if (sources) std::cout << ",ax,ay,az,total_pa,static_pa,lat_deg,lon_deg,asl_m,vn,ve,vd";
    std::cout << '\n';
    if (stepped) std::cout.flush();
    for (int tick=1; tick<=2000; ++tick) {
        if (stepped) {
            std::string request;
            if (!std::getline(std::cin,request)) throw std::runtime_error("Missing world request");
            if (request=="STOP") return 0;
            if (request!="STEP "+std::to_string(tick)) throw std::runtime_error("Wrong world request");
        }
        const double pulse = tick>200 && tick<=240 ? .12 : 0.;
        auto move = [](double& pos, double target, double rate) {
            pos += std::clamp(target-pos, -rate*dt, rate*dt);
        };
        move(u.pitch, test=="pitch" ? pulse : 0., 3.);
        move(u.roll, test=="roll" ? pulse : 0., 3.);
        move(u.yaw, test=="yaw" ? pulse : 0., 2.5);
        // A 1.25/s ramp takes exactly 48 ticks from 30% to zero.
        // Count ticks to avoid a residual positive command on tick 248.
        if (test=="cut" && tick>200) u.throttle = .3*std::max(248-tick,0)/48;
        auto t = aircraft.step(u);
        const double watts = aircraft.motorWatts();
        remaining -= (watts/TERN_efficiency + TERN_hotel_w)*dt/3600;
        if (!(remaining>0 && t.agl_m>0 && std::isfinite(watts)))
            throw std::runtime_error("Beyond the airborne battery bench");
        std::cout << tick << ',' << tick*dt << ',' << u.pitch << ',' << u.roll << ',' << u.yaw
                  << ',' << u.throttle << ',' << t.agl_m << ',' << t.airspeed_mps << ','
                  << t.roll_rad << ',' << t.pitch_rad << ',' << t.heading_rad << ','
                  << t.p_rad_s << ',' << t.q_rad_s << ',' << t.r_rad_s << ',' << aircraft.rpm()
                  << ',' << aircraft.thrustN() << ',' << watts << ',' << remaining
                  << ',' << aircraft.advanceRatio() << ',' << aircraft.propellerLoadWatts();
        if (sources) {
            const auto v = aircraft.instruments();
            std::cout << ',' << v.forward << ',' << v.right << ',' << v.down << ','
                      << v.totalPa << ',' << v.staticPa << ',' << t.latitude_deg << ','
                      << t.longitude_deg << ',' << t.altitude_m << ',' << t.north_mps
                      << ',' << t.east_mps << ',' << t.down_mps;
        }
        std::cout << '\n';
        if (stepped) std::cout.flush();
    }
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
