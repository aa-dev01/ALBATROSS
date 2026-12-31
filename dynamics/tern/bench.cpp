// Recorded open-loop inputs only. No estimator, trim, sensor feedback or board interface.
#include <albatross/dynamics.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
// Consume the entire airborne tape before exposing any world output.
// Each channel has at most one new target within a 5 ms interval.
struct Pulse { int offset_us, width_us; };
using Tape = std::array<std::array<Pulse,5>,2000>;
Tape readTape() {
    Tape tape{};
    std::string line;
    for (unsigned i=0;i<tape.size();++i) {
        if (!std::getline(std::cin,line)) throw std::runtime_error("Short actuator tape");
        std::istringstream input(line);
        std::string expected = std::to_string(i+1);
        int tick;
        if (!(input>>tick) || tick!=static_cast<int>(i+1)) throw std::runtime_error("Bad actuator tick");
        for (auto& [offset,width] : tape[i]) {
            if (!(input>>offset>>width) || offset<0 || offset>=5000 || width<1000 || width>2000)
                throw std::runtime_error("Bad actuator timing or width");
            expected += " "+std::to_string(offset)+" "+std::to_string(width);
        }
        if (line!=expected) throw std::runtime_error("Malformed actuator tape");
    }
    if (std::getline(std::cin,line) || !std::cin.eof()) throw std::runtime_error("Trailing actuator data");
    return tape;
}
}

int main(int argc, char** argv) try {
    using namespace albatross;
    bool lag=false, jam=false, outage=false;
    if (argc>3 && std::string_view(argv[1])=="pulses" && std::string_view(argv[2])=="--sources") {
        for (int i=3;i<argc;++i) {
            const std::string_view opt = argv[i];
            if (opt=="--lag" && !lag) lag=true;
            else if (opt=="--jam" && !jam) jam=true;
            else if (opt=="--outage" && !outage) outage=true;
            else throw std::invalid_argument("Invalid actuator effect");
        }
        argc=3;
    }
    const bool stepped = argc == 3 && std::string_view(argv[2]) == "--step-sources";
    const bool sources = stepped || (argc == 3 && std::string_view(argv[2]) == "--sources");
    const std::string_view test = argc == 2 || sources ? argv[1] : "";
    const bool playback = test=="pulses" && sources && !stepped;
    if (!playback && test!="neutral" && test!="roll" && test!="pitch" && test!="yaw" && test!="cut")
        throw std::invalid_argument("tern-bench neutral|roll|pitch|yaw|cut [--sources|--step-sources] or pulses --sources");
    const auto tape = playback ? readTape() : Tape{};
    // Width order is elevator, left, right, rudder, motor. Integer units of
    // 1e-8 normalized travel give exact rates even for a single microsecond.
    std::array<int,5> actual{0,0,0,0,30000000}, target = actual;
    constexpr std::array<int,5> rates{300,300,300,250,125};
    constexpr double scale = 1e8;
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
    if (playback) std::cout << ",left_norm,right_norm";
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
        if (playback) {
            for (unsigned i=0;i<actual.size();++i) {
                const auto [offset,width] = tape[tick-1][i];
                auto travel = [&](int us) {
                    // Independent world-side fixture effects. A jam holds the
                    // actual travel, even when commanded widths keep changing.
                    if (jam && i==2 && tick>200 && tick<=224) return;
                    const int limit = us*rates[i]/(lag && i==2 ? 2 : 1);
                    actual[i] += std::clamp(target[i]-actual[i],-limit,limit);
                };
                travel(offset);
                target[i] = i==4 ? (width-1000)*100000 : (width-1500)*200000;
                travel(5000-offset);
            }
            // Mirrored mount. The current model represents differential
            // travel only. Keep both actual travels in the private log.
            u = {actual[0]/scale,(actual[1]+actual[2])/(2*scale),actual[3]/scale,actual[4]/scale};
        } else {
            move(u.pitch, test=="pitch" ? pulse : 0., 3.);
            move(u.roll, test=="roll" ? pulse : 0., 3.);
            move(u.yaw, test=="yaw" ? pulse : 0., 2.5);
            // A 1.25/s ramp takes exactly 48 ticks from 30% to zero.
            // Count ticks to avoid a residual positive command on tick 248.
            if (test=="cut" && tick>200) u.throttle = .3*std::max(248-tick,0)/48;
        }
        // Open the motor feed after ESC travel. The avionics stay powered.
        if (outage && tick>200 && tick<=248) u.throttle=0;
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
        if (playback) std::cout << ',' << actual[1]/scale << ',' << actual[2]/scale;
        std::cout << '\n';
        if (stepped) std::cout.flush();
    }
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
