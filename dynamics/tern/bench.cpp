// Recorded open-loop inputs only. No estimator, trim, sensor feedback or board interface.
#include <albatross/tern_outputs.hpp>
#include <vector>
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
struct Event { int us,channel,level; };
std::vector<Event> readEvents() {
    // Channels 0..4 are measured wires. Channel 5 is a separate, explicit
    // observer-side test event (reset or enable), never part of a pulse.
    std::vector<Event> events;
    std::string line;
    while (std::getline(std::cin,line)) {
        Event e{};
        std::istringstream input(line);
        if (!(input>>e.us>>e.channel>>e.level) || e.us<0 || e.us>=10000000 ||
            e.channel<0 || e.channel>5 || e.level<0 || e.level>1 || events.size()>=100000 ||
            (!events.empty() && (e.us<events.back().us ||
              (e.us==events.back().us && e.channel<=events.back().channel))) ||
            line!=std::to_string(e.us)+" "+std::to_string(e.channel)+" "+std::to_string(e.level))
            throw std::runtime_error("Invalid output event");
        events.push_back(e);
    }
    if (!std::cin.eof()) throw std::runtime_error("Output stream error");
    return events;
}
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
    if (argc>3 && (std::string_view(argv[1])=="pulses" || std::string_view(argv[1])=="edges") && std::string_view(argv[2])=="--sources") {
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
    const bool edges=(test=="edges" || test=="reset") && sources && !stepped;
    if (!edges && !playback && test!="neutral" && test!="roll" && test!="pitch" && test!="yaw" && test!="cut")
        throw std::invalid_argument("tern-bench neutral|roll|pitch|yaw|cut [--sources|--step-sources] or pulses|edges|reset --sources");
    const auto tape = playback ? readTape() : Tape{};
    TernActuators servos;
    const auto events = edges ? readEvents() : std::vector<Event>{};
    Outputs receiver(test=="edges");
    size_t cursor=0;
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
    if (playback || edges) std::cout << ",left_norm,right_norm";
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
        if (edges) {
            const int end=tick*5000;
            const bool stuck=jam && tick>200 && tick<=224;
            while (cursor<events.size() && events[cursor].us<end) {
                const auto e=events[cursor++];
                receiver.until(e.us,true,stuck,lag);
                if (e.channel<5) receiver.edge(e.channel,e.level);
                else if (e.level) receiver.enable();
                else receiver.reset();
            }
            receiver.until(end,false,stuck,lag);
            servos=receiver.actual();
            u=servos.controls();
        } else if (playback) {
            for (unsigned i=0;i<5;++i) {
                const auto [offset,width] = tape[tick-1][i];
                servos.advance(i,offset,width,jam && i==2 && tick>200 && tick<=224,lag && i==2);
            }
            u = servos.controls();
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
        if (playback || edges) std::cout << ',' << servos.position(1) << ',' << servos.position(2);
        std::cout << '\n';
        if (stepped) std::cout.flush();
    }
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
