#include "recording.hpp"
#include <algorithm>
#include <bit>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <unistd.h>

namespace albatross {
namespace {
constexpr std::string_view magic = "ALBATROSS-1";
std::string header(uint64_t seed, Drive drive, int frontMetres, bool coupledWing) {
    const std::string suffix=frontMetres ? " FRONT "+std::to_string(frontMetres) : "";
    if (drive == Drive::tern)
        return std::string("ALBATROSS-3 JSBSim-1.3.3-66f7fafc/Tern-A1/EDDI-airborne-") +
            (coupledWing ? "v2 " : "v1 ") +
            std::to_string(hz) + " " + std::to_string(seed) + suffix;
    if (drive != Drive::piston)
        return "ALBATROSS-2 " + std::string(model_id) +
            (drive == Drive::reserve ? "/E48-reserve-v1 " : "/E48-full-v1 ") +
            std::to_string(hz) + " " + std::to_string(seed) + suffix;
    return std::string(magic) + " " + std::string(model_id) + " " +
           std::to_string(hz) + " " + std::to_string(seed) + suffix;
}
}

std::string encode(const Entry& row) {
    // Decimal integer tokens, then exact binary64 bit patterns in hex. No
    // struct padding, wall times, locale, rounded positions or platform paths.
    const auto& [input, f] = row;
    const auto& t = f.truth;
    std::string line = std::to_string(f.tick) + " " + std::to_string(input.hazards);
    line.reserve(544);
    auto value = [&](double x) {
        char buf[16];
        auto end = std::to_chars(buf, buf + sizeof buf, std::bit_cast<uint64_t>(x), 16).ptr;
        line += ' ';
        line.append(buf, end);
    };
    for (auto c : {input.command, f.applied}) {
        value(c.pitch); value(c.roll); value(c.yaw); value(c.throttle);
    }
    for (double x : {t.latitude_deg, t.longitude_deg, t.altitude_m, t.agl_m, t.roll_rad,
                     t.pitch_rad, t.heading_rad, t.airspeed_mps, t.north_mps, t.east_mps,
                     t.down_mps, t.p_rad_s, t.q_rad_s, t.r_rad_s, f.wind.north_mps,
                     f.wind.east_mps, f.wind.down_mps, f.bias, f.air.speed_mps}) value(x);
    if (f.terrain) value(f.clearance_m);
    const auto& p = f.power;
    if (p.tern) { value(f.left); value(f.right); }
    if (p.electric)
        for (double v : {p.charge,p.volts,p.amps,p.shaft_w,p.loss_w,p.used_wh,p.rpm,p.thrust_n}) value(v);
    if (f.cell.active)
        for (double v : {f.cell.east,f.cell.north,f.cell.rain,f.cell.cloud,f.cell.flash}) value(v);
    if (input.hazards & (thermals|front|gradient)) {
        for (double v:f.wing.up) value(v);
        value(f.wing.roll);
    }
    return line + " " + std::to_string(f.air.sampled_at) + " " + (f.air.valid ? "1" : "0");
}

Tape recordTern(unsigned omissions,bool reenable) {
    Tape tape{demoSeed,{},Drive::tern};
    World world(demoSeed,Drive::tern);
    for (unsigned i=0;i<2000;++i) {
        Input input{{0,i>=200 && i<240 ? .12 : 0.,0,.3},0};
        if ((i==200 && omissions) || (i==204 && omissions==2)) input.hazards=missRight;
        if (i==216 && reenable) input.hazards=motorEnable;
        tape.rows.push_back({input,world.advance(input)});
    }
    return tape;
}

void recordDemo(Tape& tape, World& world, bool berlin, bool oceanDemo) {
    // Fixed manual stick positions and a fault timetable. No state feedback.
    tape.rows.reserve(hz * 60);
    for (unsigned i = 0; i < hz * 60; ++i) {
        Input input;
        input.hazards = noise | delay | drift;
        if (i >= 6 * hz && i < 19 * hz) input.hazards |= gust;
        if (i >= 10 * hz && i < 14 * hz) input.hazards |= freeze;
        if (i >= 21 * hz && i < 23 * hz) input.hazards |= dropout;
        if (i >= 24 * hz && i < 25 * hz) input.command.roll = 0.06;
        if (i >= 25 * hz && i < 26 * hz) input.command.roll = -0.06;
        if (oceanDemo) input.hazards = ocean;
        if (berlin) input.hazards = relief | weather;
        if (tape.drive != Drive::piston) {
            input.hazards = relief | weather | storm;
            if (i >= 8*hz && i < 13*hz) input.command.throttle = 1.;
            if (i >= 18*hz && i < 22*hz) input.command.throttle = .35;
        }
        tape.rows.push_back({input, world.advance(input)});
        if ((berlin || oceanDemo || tape.drive != Drive::piston) && world.frame().clearance_m < 1.) break;
    }
}

void Tape::save(const std::filesystem::path& path) const {
    // Stage in the same directory. link() publishes the complete recording
    // atomically and refuses an existing name, including a dangling symlink.
    auto temp = (path.parent_path() / ".albatross-XXXXXX").string();
    const int fd = ::mkstemp(temp.data());
    if (fd < 0) throw std::system_error(errno, std::generic_category(), "Cannot stage recording");
    struct Cleanup {
        const char* name;
        ~Cleanup() { ::unlink(name); }
    } cleanup{temp.c_str()};
    auto close_file = [](std::FILE* file) { std::fclose(file); };
    std::unique_ptr<std::FILE, decltype(close_file)> out(::fdopen(fd, "wb"));
    if (!out) {
        const int error = errno;
        ::close(fd);
        throw std::system_error(error, std::generic_category(), "Cannot open recording");
    }
    auto write = [&](const std::string& line) {
        if (std::fputs(line.c_str(), out.get()) == EOF || std::fputc('\n', out.get()) == EOF)
            throw std::system_error(errno, std::generic_category(), "Cannot write recording");
    };
    // Keep every unchanged scenario byte-identical, including historical v1 tapes.
    const bool coupled = drive==Drive::tern && !legacyTernWing &&
        std::ranges::any_of(rows, [](const auto& r){ return r.input.hazards & gradient; });
    write(header(seed,drive,frontMetres,coupled));
    for (const auto& row : rows) write(encode(row));
    write("END " + std::to_string(rows.size()));
    if (std::fclose(out.release()) == EOF)
        throw std::system_error(errno, std::generic_category(), "Cannot finish recording");
    if (::link(temp.c_str(), path.c_str()) != 0) {
        const int error = errno;
        throw std::system_error(error, std::generic_category(), "Cannot save " + path.string());
    }
}

Tape Tape::replay(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("Cannot open recording: " + path.string());
    in.exceptions(std::ios::badbit);
    std::string line, tag, model;
    unsigned freq{};
    Tape tape{};
    if (!std::getline(in, line)) throw std::runtime_error("Missing recording header");
    std::istringstream fields(line);
    if (!(fields >> tag >> model >> freq >> tape.seed))
        throw std::runtime_error("Unreadable recording");
    std::string extension;
    if (fields >> extension) {
        if (extension!="FRONT" || !(fields >> tape.frontMetres))
            throw std::runtime_error("Invalid recording extension");
    }
    if (tag == "ALBATROSS-3") tape.drive=Drive::tern;
    if (tag == "ALBATROSS-2")
        tape.drive = model.ends_with("/E48-reserve-v1") ? Drive::reserve : Drive::electric;
    const bool coupled=tape.drive==Drive::tern && model.ends_with("/EDDI-airborne-v2");
    const bool oldWing=tape.drive==Drive::tern && !coupled;
    if (line != header(tape.seed,tape.drive,tape.frontMetres,coupled)) throw std::runtime_error("Incompatible recording");
    World world(tape.seed,tape.drive,tape.frontMetres,oldWing);
    while (std::getline(in, line)) {
        if (line == "END " + std::to_string(tape.rows.size()) && !in.eof() &&
            in.peek() == std::char_traits<char>::eof()) return tape;
        std::istringstream fields(line);
        Input input;
        uint64_t tick{};
        auto& c = input.command;
        fields >> tick >> input.hazards >> std::hex;
        for (auto dest : {&c.pitch, &c.roll, &c.yaw, &c.throttle}) {
            uint64_t bits{};
            if (!(fields >> bits)) throw std::runtime_error("Malformed recording row");
            *dest = std::bit_cast<double>(bits);
        }
        if (oldWing && (input.hazards & gradient)) tape.legacyTernWing=true;
        Entry row{input, world.advance(input)};
        if (line != encode(row)) {
            throw std::runtime_error("Divergence at tick " + std::to_string(row.frame.tick));
        }
        tape.rows.push_back(row);
    }
    throw std::runtime_error("Recording is truncated");
}
} // namespace albatross
