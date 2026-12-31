#include "investigation.hpp"
#include <algorithm>
#include <bit>
#include <stdexcept>

namespace albatross {
void Differences::observe(const Entry& a, const Entry& b) {
    const auto tick = a.frame.tick;
    const auto& u = a.input.command;
    const auto& v = b.input.command;
    if (!input && (a.input.hazards != b.input.hazards || u.pitch != v.pitch || u.roll != v.roll ||
                   u.yaw != v.yaw || u.throttle != v.throttle)) input = tick;
    const auto& p = a.frame.air;
    const auto& q = b.frame.air;
    // A dropped packet conveys no reading, even if a private pipeline slot exists.
    if (!packet && (p.valid != q.valid || (p.valid && (p.sampled_at != q.sampled_at ||
                                                      p.speed_mps != q.speed_mps)))) packet = tick;
    const auto& x = a.frame.truth;
    const auto& y = b.frame.truth;
    if (!motion && (x.latitude_deg != y.latitude_deg || x.longitude_deg != y.longitude_deg ||
        x.altitude_m != y.altitude_m || x.roll_rad != y.roll_rad || x.pitch_rad != y.pitch_rad ||
        x.heading_rad != y.heading_rad || x.north_mps != y.north_mps || x.east_mps != y.east_mps ||
        x.down_mps != y.down_mps || x.p_rad_s != y.p_rad_s || x.q_rad_s != y.q_rad_s ||
        x.r_rad_s != y.r_rad_s)) motion = tick;
}

unsigned usedSwitches(const Tape& source, size_t start) {
    unsigned used = 0;
    for (size_t i = start ? start-1 : 0; i < source.rows.size(); ++i)
        used |= source.rows[i].input.hazards;
    return used;
}

Trial::Trial(const Tape& source, unsigned bit, size_t tick)
    : tape{source.seed, {}, source.drive,source.frontMetres,source.legacyTernWing}, removed(bit), start(tick) {
    if (!tick || !std::has_single_bit(bit) || !(usedSwitches(source,tick) & bit))
        throw std::invalid_argument("Choose one switch used in the selected interval");
    world = std::make_unique<World>(source.seed, source.drive, source.frontMetres,source.legacyTernWing);
    tape.rows.reserve(source.rows.size());
}

void Trial::advance(const Tape& source, size_t count) {
    while (world && count--) {
        const auto& original = source.rows.at(tape.rows.size());
        auto input = original.input;
        if (original.frame.tick >= start) input.hazards &= ~removed;
        tape.rows.push_back({input,world->advance(input)});
        const auto& row = tape.rows.back();
        if (!first.input && input.hazards == original.input.hazards && encode(row) != encode(original))
            throw std::runtime_error("Replay diverged before the intervention at tick " +
                                     std::to_string(row.frame.tick));
        first.observe(original,row);
        stopped = row.frame.clearance_m < 1.;
        if (stopped || tape.rows.size() == source.rows.size()) world.reset();
    }
}
} // namespace albatross
