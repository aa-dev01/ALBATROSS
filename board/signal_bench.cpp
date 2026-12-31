// Isolated world-side signal source and passive SystemC edge recorder.
// The input tape contains only scheduled transitions. No PL or guest.
#include <systemc>
#include <array>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace sc_core;
constexpr uint64_t step = 5'000'000, duration = 2000*step;
struct Edge {
    uint64_t ns;
    unsigned pin, value;
    bool operator==(const Edge&) const = default;
};

std::vector<Edge> load() {
    std::vector<Edge> events;
    std::array<unsigned,2> levels{1,0};
    std::string line;
    while (std::getline(std::cin,line)) {
        std::istringstream input(line);
        Edge e{};
        if (!(input>>e.ns>>e.pin>>e.value) || e.pin>1 || e.value>1 || e.ns>=duration ||
            e.value==levels[e.pin] || events.size()>=100000 ||
            line!=std::to_string(e.ns)+" "+std::to_string(e.pin)+" "+std::to_string(e.value))
            throw std::runtime_error("Invalid signal tape");
        if (!events.empty()) {
            const auto& prev = events.back();
            if (e.ns<prev.ns || (e.ns==prev.ns && e.pin<=prev.pin))
                throw std::runtime_error("Out of order or conflicting edges");
        }
        levels[e.pin] = e.value;
        events.push_back(e);
    }
    if (!std::cin.eof()) throw std::runtime_error("Input failure");
    return events;
}

struct Fixture : sc_module {
    sc_signal<bool> serial{"serial",true}, shaft{"shaft",false};
    const std::vector<Edge> tape = load();
    size_t seen{};
    SC_CTOR(Fixture) {
        SC_THREAD(drive);
        SC_METHOD(record);
        sensitive << serial << shaft;
        dont_initialize();
    }
    void drive() {
        for (auto e : tape) {
            const auto target = sc_time::from_value(e.ns);
            if (target>sc_time_stamp()) wait(target-sc_time_stamp());
            (e.pin ? shaft : serial).write(e.value!=0);
        }
    }
    void observe(unsigned pin,bool high) {
        const Edge e{sc_time_stamp().value(),pin,unsigned(high)};
        if (seen>=tape.size() || tape[seen]!=e) throw std::runtime_error("Unexpected signal edge");
        ++seen;
        std::cout << e.ns << ' ' << pin << ' ' << e.value << '\n';
    }
    void record() {
        if (serial.event()) observe(0,serial.read());
        if (shaft.event()) observe(1,shaft.read());
    }
};
}

int sc_main(int argc,char** argv) try {
    const std::string mode = argc==2 ? argv[1] : "";
    if (mode!="full" && mode!="stepped") throw std::runtime_error("signal-bench full|stepped");
    sc_set_time_resolution(1,SC_NS);
    Fixture fixture("signals");
    const auto window = mode=="full" ? duration : step;
    for (uint64_t end=window;end<=duration;end+=window) {
        sc_start(sc_time::from_value(window),SC_RUN_TO_TIME);
        // Half-open windows. An edge exactly at end belongs to the next grant.
        const auto n = fixture.seen;
        if (sc_time_stamp().value()!=end || (n && fixture.tape[n-1].ns>=end) ||
            (n<fixture.tape.size() && fixture.tape[n].ns<end))
            throw std::runtime_error("Incorrect signal boundary");
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
