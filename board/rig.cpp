// Open-loop test equipment only. The stock SPI and I2C engines share a
// SystemC time base with the seven discrete signals.
#include "imu/fixture.hpp"
#include "pressure/fixture.hpp"
#include <tuple>

namespace {
using namespace sc_core;
using albatross::imu::fixture::require;
using Imu = albatross::imu::fixture::Bench;
using Bus = albatross::pressure::fixture::Bench;
constexpr uint64_t step = 5'000'000, duration = 2000*step;
struct Edge {
    uint64_t ns;
    unsigned pin,level;
    bool operator==(const Edge&) const = default;
};

struct Lines : sc_module {
    sc_vector<sc_signal<bool>> pins{"pins",7};
    std::vector<Edge> edges;
    size_t seen{};
    SC_CTOR(Lines) {
        pins[0].write(true);
        SC_THREAD(play);
        SC_METHOD(sample);
        for (auto& pin : pins) sensitive << pin;
        dont_initialize();
    }
    void load() {
        std::array<unsigned,7> levels{1};
        std::string line;
        while (std::getline(std::cin,line)) {
            std::istringstream input(line);
            Edge e{};
            require((input>>e.ns>>e.pin>>e.level) && e.ns>=40 && e.ns<duration &&
                    e.pin<levels.size() && e.level<=1 && e.level!=levels[e.pin] &&
                    line==std::to_string(e.ns)+" "+std::to_string(e.pin)+" "+std::to_string(e.level) &&
                    edges.size()<100000,"Invalid pin stimulus");
            if (!edges.empty()) {
                const auto& prev=edges.back();
                require(std::tie(prev.ns,prev.pin)<std::tie(e.ns,e.pin),"Unordered edges");
            }
            edges.push_back(e);
            levels[e.pin] = e.level;
        }
        require(std::cin.eof(),"Cannot read pin stimulus");
    }
    void play() {
        for (const auto& e : edges) {
            const auto target = sc_time::from_value(e.ns*1000);
            if (target>sc_time_stamp()) wait(target-sc_time_stamp());
            pins[e.pin].write(e.level);
        }
    }
    void sample() {
        if (sc_time_stamp()==SC_ZERO_TIME) return;
        for (unsigned i=0;i<pins.size();++i) if (pins[i].event()) {
            const auto ps = sc_time_stamp().value();
            const Edge edge{ps/1000,i,unsigned(pins[i].read())};
            require(ps%1000==0 && seen<edges.size() && edges[seen]==edge,"Pin mismatch");
            ++seen;
            std::cout << ps << ",pin" << i << ',' << edge.level << '\n';
        }
    }
};
}

namespace {
struct Frame {
    bool imu{};
    albatross::imu::Axes axes{};
    std::array<int64_t,4> codes{};
    unsigned mask{};
    void load(unsigned tick) {
        std::string line;
        require(bool(std::getline(std::cin,line)),"Missing frame");
        std::istringstream input(line);
        unsigned number;
        require((input>>number>>mask) && number==tick && mask<32 && (tick>1 || !mask),
                "Invalid conversion frame");
        std::string canonical = std::to_string(tick)+" "+std::to_string(mask);
        imu = mask&16;
        if (imu) for (auto& code : axes) {
            require(bool(input>>code),"Invalid axis");
            canonical += " "+std::to_string(code);
        }
        for (unsigned i=0;i<4;++i) if (mask&(1u<<i)) {
            require((input>>codes[i]) && albatross::pressure::Sensor::accepts(Bus::addresses[i],codes[i]),
                    "Invalid instrument code");
            canonical += " "+std::to_string(codes[i]);
        }
        require(canonical==line,"Malformed frame");
    }
    void publish(Imu& fast,Bus& slow) const {
        if (imu) fast.publish(axes);
        for (unsigned i=0;i<4;++i) if (mask&(1u<<i)) {
            require(slow.bus.devices.idle() && slow.port->publish(slow.device[i],codes[i]),
                    "I2C publication failed");
            albatross::pressure::fixture::log_event(Bus::names[i],i ? codes[i] : uint16_t(codes[i]));
        }
    }
};
}

int sc_main(int argc,char** argv) try {
    require(argc==6,"tern-rig SPI IMU I2C PRESSURE shared-MODE");
    sc_set_time_resolution(1,SC_PS);
    Imu fast("fast",argv[1],argv[2],0,2000,true);
    Bus slow("slow",argv[3],argv[4],argv[5],true);
    const bool boundary = slow.mode=="boundary";
    Lines lines("discrete");
    std::vector<Frame> frames(2000);
    for (unsigned i=0;i<frames.size();++i) frames[i].load(i+1);
    lines.load();
    sc_start(SC_ZERO_TIME);
    while (sc_pending_activity_at_current_time()) sc_start(SC_ZERO_TIME);
    fast.spi.cold_start();
    slow.bus.cold_start();
    require(lines.pins[0].read() && !fast.reset_n.read() && !slow.reset_n.read() &&
            !fast.drdy.read(),"Bad initial levels");
    for (unsigned i=1;i<lines.pins.size();++i) require(!lines.pins[i].read(),"High at startup");
    for (unsigned tick=0;tick<=frames.size();++tick) {
        if (tick) frames[tick-1].publish(fast,slow);
        const auto end = sc_time::from_value((tick*step+(tick==frames.size() ? 10000 : step))*1000);
        while (sc_time_stamp()<end) {
            sc_start(end-sc_time_stamp(),SC_RUN_TO_TIME);
            if (sc_time_stamp()<end) {
                // A device timer paused the simulation inside this grant.
                while (sc_pending_activity_at_current_time()) sc_start(SC_ZERO_TIME);
                const bool fired=slow.bus.devices.drain_due();
                if (boundary && fired)
                    std::cerr << "DRAIN ps=" << sc_time_stamp().value() << " seen=" << lines.seen << '\n';
            }
        }
        const auto n = lines.seen;
        require(sc_time_stamp()==end && (!n || lines.edges[n-1].ns*1000<end.value()) &&
                (n==lines.edges.size() || lines.edges[n].ns*1000>=end.value()),"Bad grant");
        if (boundary && tick==399)
            std::cerr << "HOLD ps=" << end.value() << " seen=" << n
                      << " due=" << slow.bus.devices.next_deadline() << '\n';
        fast.check_idle();
        require(slow.reset_n.read() && fast.samples==104*tick && fast.rx_edges==13*tick,
                "Invalid read count");
        if (tick==0) require(fast.events.str()=="0,drdy,0;","Bad SPI startup");
        else std::cout << "SPI " << tick << ' ' << end.value() << ' ' << fast.events.str() << '\n';
        fast.events.str("");
    }
    if (boundary)
        std::cerr << "SPI bursts=" << fast.bursts << " min_ps=" << fast.min_hold_ps
                  << " max_ps=" << fast.max_hold_ps << '\n';
    require(slow.done && fast.done && lines.seen==lines.edges.size(),"Unfinished trial");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
