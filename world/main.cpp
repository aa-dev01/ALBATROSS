#include "recording.hpp"
#include "first_breath.hpp"
#include "prism.hpp"
#include "acoustics.hpp"
#include "locator.hpp"
#include "iron.hpp"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <stdexcept>

using namespace albatross;

namespace {
constexpr uint64_t seed = demoSeed;
uint64_t number(std::string_view text) {
    uint64_t n{};
    auto [p, ec] = std::from_chars(text.data(), text.data()+text.size(), n);
    if (ec != std::errc{} || p != text.data()+text.size())
        throw std::invalid_argument("Expected unsigned integer");
    return n;
}

// The Level 0 fixture transports only a probe byte and a wrapping sequence.
// Validate the full GPIO return inside the world before touching JSBSim.
int diagnostic() {
    World world(seed);
    Input pilot;
    pilot.hazards = gust | noise | drift | delay;
    std::cout << "READY " << model_id << ' ' << hz << ' ' << seed << std::endl;
    std::string line;
    bool outstanding=false;
    unsigned expected=0;
    while (std::getline(std::cin, line)) {
        const auto& f = world.frame();
        if (!outstanding && line == "sample") {
            if (!f.air.valid) throw std::runtime_error("Missing diagnostic sample");
            auto speed = static_cast<unsigned>(std::clamp(f.air.speed_mps * 2, 0., 127.));
            unsigned token = speed | ((f.tick & 1) ? 0u : 128u);
            expected=token | ((f.tick % 32) << 8);
            outstanding=true;
            std::cout << f.tick << ' ' << token << std::endl;
        } else if (outstanding && line == "advance " + std::to_string(expected)) {
            outstanding=false;
            std::cout << encode({pilot, world.advance(pilot)}) << std::endl;
        } else throw std::invalid_argument("Out-of-order command or incorrect loopback word");
    }
    if (outstanding) throw std::runtime_error("Missing loopback word");
    return 0;
}

// Only timing crosses the boundary. The source tape supplies pilot inputs
// and the seed. Recompute every frame after the corresponding board hold.
int window_world(const char* source, const char* destination, uint64_t count) {
    static_assert(1'000'000'000 % hz == 0);
    constexpr uint64_t period = 1'000'000'000 / hz;
    const auto reference = Tape::replay(source);
    if (!count || count > reference.rows.size()) throw std::invalid_argument("Invalid tape range");
    Tape measured{reference.seed, {}, reference.drive,reference.frontMetres,reference.legacyTernWing};
    World world(reference.seed,reference.drive,reference.frontMetres,reference.legacyTernWing);
    measured.rows.reserve(count);
    std::cout << "READY " << count << ' ' << period << std::endl;
    std::string command;
    for (uint64_t i = 1; i <= count; ++i) {
        const auto key = std::to_string(i) + " " + std::to_string(i * period);
        if (!std::getline(std::cin, command) || command != "STEP " + key)
            throw std::runtime_error("Missing or out-of-order board hold at " + key);
        const auto& original = reference.rows[i - 1];
        measured.rows.push_back({original.input, world.advance(original.input)});
        if (encode(measured.rows.back()) != encode(original))
            throw std::runtime_error("World diverged at " + key);
        std::cout << "DONE " << key << std::endl;
    }
    if (!std::getline(std::cin, command) || command != "SAVE")
        throw std::runtime_error("Missing final confirmation");
    measured.save(destination);
    std::cout << "SAVED " << count << std::endl;
    return 0;
}
}

int main(int argc, char** argv) try {
    auto arg = [&](int i) -> std::string_view { return i < argc ? argv[i] : ""; };
    if (argc == 2 && arg(1) == "--diagnostic-world") return diagnostic();
    if ((argc==3 || argc==4 || argc==4+iron::Count) && arg(1)=="--iron-csv") {
        auto mask=argc>=4?number(arg(3)):1;
        if (mask>255) throw std::invalid_argument("Expected a fault mask from 0 to 255");
        auto starts=iron::Rack::defaults();
        if (argc>4) for (int i=0;i<iron::Count;++i) starts[i]=number(arg(4+i));
        iron::Rack(Tape::replay(argv[2]),mask,starts).report(std::cout);
        return 0;
    }
    if (argc==3 && arg(1)=="--arrivals") {
        ListeningPost(Tape::replay(argv[2])).report(std::cout);
        return 0;
    }
    if (argc==7 && arg(1)=="--locate-wav") {
        locator::Marks marks;
        for (int i=0;i<5;++i) marks[i]=locator::readWav(argv[i+2]);
        locator::report(std::cout,marks,locator::solve(marks,5.2,1.4));
        return 0;
    }
    if (argc==5 && arg(1)=="--render-mic") {
        auto station=number(arg(3));
        if (station<1 || station>5) throw std::invalid_argument("Choose microphone 1 through 5");
        renderAudio(Tape::replay(argv[2]),argv[4],station-1);
        return 0;
    }
    if (argc==3 && arg(1)=="--sweep") {
        const auto source=Tape::replay(argv[2]);
        Prism experiment(source);
        while (experiment.running()) experiment.advance(source,1000);
        experiment.report(source,std::cout);
        return 0;
    }
    if (argc == 5 && arg(1) == "--window-world") return window_world(argv[2], argv[3], number(arg(4)));
    if (argc == 4 && arg(1) == "--render-audio") {
        renderAudio(Tape::replay(argv[2]),argv[3]);
        return 0;
    }
    if (argc==3 && arg(1)=="--audit-tern") {
        const auto tape=Tape::replay(argv[2]);
        if (tape.drive!=Drive::tern || tape.rows.empty())
            throw std::invalid_argument("Expected a nonempty Tern recording");
        std::cout << "tick,advance_ratio,eval_rpm,rpm,rho_kg_m3,thrust_n,prop_load_w,shaft_w,"
                     "outside_table,first_outside,left_up,right_up,air_roll,body_rate,bank_rad,agl_m,legacy_wing\n"
                  << std::setprecision(17);
        for (const auto& entry:tape.rows) {
            const auto& f=entry.frame;
            const auto& p=f.power;
            std::cout << f.tick << ',' << p.advanceRatio << ',' << p.evaluationRpm << ',' << p.rpm
                      << ',' << p.density << ',' << p.thrust_n << ',' << p.propLoadW << ',' << p.shaft_w
                      << ',' << p.outsidePropTable() << ',' << p.firstOutside << ',' << f.wing.up.front()
                      << ',' << f.wing.up.back() << ',' << f.wing.roll << ',' << f.truth.p_rad_s
                      << ',' << f.truth.roll_rad << ',' << f.truth.agl_m << ',' << tape.legacyTernWing << '\n';
        }
        return 0;
    }
    if (argc==3 && (arg(1)=="--record-tern-front" || arg(1)=="--record-tern-front-control" ||
                    arg(1)=="--record-tern-neutral")) {
        Tape tape{demoSeed,{},Drive::tern};
        World world(demoSeed,Drive::tern);
        const bool calm=arg(1)=="--record-tern-neutral";
        const Input fixed{{0,0,0,.3},calm ? 0u : arg(1)=="--record-tern-front" ? front|gradient : front};
        for (unsigned i=0;i<(calm?60:10)*hz;++i) {
            tape.rows.push_back({fixed,world.advance(fixed)});
            if (world.frame().clearance_m<=0) break;
        }
        tape.save(argv[2]);
        return 0;
    }
    bool showReview=false;
#ifdef ALBATROSS_DISPLAY
    showReview=(argc==3 || (argc==5 && arg(3)=="--snapshot")) && arg(1)=="--first-breath";
#endif
    if (showReview || (argc==3 && arg(1)=="--review-level1")) {
        auto tape=Tape::replay(argv[2]);
        if (tape.drive!=Drive::tern) throw std::invalid_argument("Expected a Tern recording");
        World world(tape.seed,Drive::tern,tape.frontMetres);
        namespace gate=first_breath;
        const auto start=gate::initial(world.frame());
        gate::Scorer score(gate::Source::manual,start);
        for (const auto& entry:tape.rows)
            score.sample(gate::observe(entry.frame,entry.frame.tick*5000000,true,entry.input.hazards!=0));
        const auto result=score.finish(true);
        std::cout << result.status << "  pilot recording  " << result.samples << " samples\n";
        std::cout << std::setprecision(12) << "Initial ASL (m)  " << start.asl << '\n';
        if (!result.first.reason.empty())
            std::cout << "First issue at tick " << result.first.tick << "  " << result.first.reason
                      << "  " << result.first.value << '\n';
#ifdef ALBATROSS_DISPLAY
        if (showReview)
            display(std::move(tape),argc==5 ? argv[4] : "",false,
                    result.first.reason.empty() ? result.samples : result.first.tick);
#endif
        return 0;
    }
    if (argc==3 && (arg(1)=="--record-tern" || arg(1)=="--record-tern-loss" ||
                    arg(1)=="--record-tern-timeout" || arg(1)=="--record-tern-reenable")) {
        auto tape=recordTern(arg(1)=="--record-tern" ? 0 : arg(1)=="--record-tern-loss" ? 1 : 2,
                             arg(1)=="--record-tern-reenable");
        tape.save(argv[2]);
        return 0;
    }
    if (argc == 3 && arg(1) == "--check") {
        auto tape = Tape::replay(argv[2]);
        std::cout << "Exact replay of " << tape.rows.size() << " ticks on this build.\n";
        return 0;
    }
    if ((argc == 3 || argc == 4) && (arg(1) == "--record" || arg(1) == "--record-berlin" ||
                                    arg(1) == "--record-tempest" || arg(1) == "--record-ocean")) {
        Tape tape{argc == 4 ? number(arg(3)) : seed, {}};
        if (arg(1) == "--record-tempest") tape.drive = Drive::reserve;
        World world(tape.seed,tape.drive);
        auto start = std::chrono::steady_clock::now();
        recordDemo(tape, world, arg(1) == "--record-berlin", arg(1) == "--record-ocean");
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        tape.save(argv[2]);
        std::cout << "World only: " << tape.rows.size() << " ticks, " << seconds
                  << " wall s, " << tape.rows.size()*dt / seconds << "x excluding load/display/file IO.\n";
        return 0;
    }
#ifdef ALBATROSS_DISPLAY
    constexpr std::pair<std::string_view,Film> films[]{
        {"--render-frames",Film::Flight},{"--render-comparison",Film::Comparison},
        {"--render-prism",Film::Prism},{"--render-listen",Film::Listening},
        {"--render-locate",Film::Backtrace},{"--render-iron",Film::Iron}};
    if (argc==3) for (const auto& [command,film]:films)
        if (arg(1)==command) {renderFrames(Tape::replay(argv[2]),film); return 0;}
    if (argc==2 && arg(1)=="tern") {
        display({seed,{},Drive::tern},{});
        return 0;
    }
    if (argc == 2 && arg(1) == "ocean") {
        display({seed, {}}, {}, true, 0, false, true);
        return 0;
    }
    if (argc == 2 && arg(1) == "tempest") {
        display({seed, {}, Drive::electric}, {}, true);
        return 0;
    }
    if (argc == 1 || (argc == 2 && (arg(1) == "--fly" || arg(1) == "berlin"))) {
        display({seed, {}}, {}, arg(1) == "berlin");
        return 0;
    }
    if ((argc == 3 || ((argc == 5 || argc == 6) && arg(3) == "--snapshot")) &&
        (arg(1) == "--replay" || arg(1) == "--inspect" || arg(1)=="--prism" || arg(1)=="--listen" || arg(1)=="--locate" || arg(1)=="--iron")) {
        bool prism=arg(1)=="--prism";
        bool listen=arg(1)=="--listen" || arg(1)=="--locate";
        display(Tape::replay(argv[2]), argc >= 5 ? argv[4] : "", false,
                argc == 6 ? number(arg(5)) : (prism || listen || arg(1)=="--iron") ? SIZE_MAX : (argc==3 && arg(1)=="--replay") ? 1 : 13*hz,
                arg(1) == "--inspect",false,prism,listen,arg(1)=="--locate",arg(1)=="--iron");
        return 0;
    }
#endif
    std::cerr << "albatross --audit-tern FILE | --record-tern-front FILE | --record-tern-front-control FILE | --record-tern-neutral FILE | --review-level1 FILE | --record-tern FILE | --record-tern-loss FILE | --record-tern-timeout FILE | --record-tern-reenable FILE | --record FILE [SEED] | --record-berlin FILE [SEED] | --record-tempest FILE [SEED] | --record-ocean FILE [SEED] | --check FILE | --render-audio FILE OUTPUT.wav"
              << " | --sweep FILE | --arrivals FILE | --render-mic FILE 1..5 OUTPUT.wav"
              << " | --locate-wav WEST INFIELD EAST NORTH SOUTH"
              << " | --iron-csv FILE [MASK [START1 ... START8]]"
#ifdef ALBATROSS_DISPLAY
              << " | --fly | tern | berlin | tempest | ocean | --render-frames FILE | --render-comparison FILE | --render-prism FILE"
              << " | --first-breath FILE [--snapshot OUTPUT.bmp] | --render-listen FILE | --render-locate FILE | --render-iron FILE | (--inspect | --replay | --prism | --listen | --locate | --iron) FILE [--snapshot OUTPUT.bmp [TICK]]"
#endif
              << '\n';
    return arg(1) == "--help" ? 0 : 2;
} catch (const std::exception& e) {
    std::cerr << "ALBATROSS: " << e.what() << '\n';
    return 1;
}
