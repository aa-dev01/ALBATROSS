#pragma once
#include "recording.hpp"
#include <optional>

namespace albatross::panel {
// Private replay evidence only. A capture describes a later bus read of a
// specific acquisition. Neither the tape nor the simulated aircraft owns it.
struct SpiWord {
    unsigned code;
    uint64_t axiLowPs;
};
struct SpiObservation {
    size_t acquisition;
    unsigned read;
    SpiWord gyroX;
    bool missedPulse;
};

inline std::optional<SpiObservation> matchArchive(const Tape& tape, SpiWord clean, SpiWord lost) {
    constexpr size_t acquisition=206;
    if (tape.drive!=Drive::tern || tape.rows.size()<acquisition || tape.frontMetres ||
        tape.seed!=demoSeed) return {};
    for (size_t i=0;i<acquisition;++i) {
        const auto& input=tape.rows[i].input;
        const auto& u=input.command;
        if (input.hazards && (i!=200 || input.hazards!=missRight)) return {};
        if (u.pitch!=0 || u.yaw!=0 || u.throttle!=.3 || u.roll!=(i>=200?.12:0.)) return {};
    }
    const bool missing=tape.rows[200].input.hazards & missRight;
    return SpiObservation{acquisition,207,missing?lost:clean,missing};
}

// Native-only provider. No fallback to a synthetic word on an unknown history.
std::optional<SpiObservation> spiObservation(const Tape& tape);
}
