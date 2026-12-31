#pragma once
#include "world.hpp"
#include <cmath>
#include <numbers>
#include <string_view>

namespace albatross::first_breath {
// Private observer only. Source is a property of the trusted host connection,
// never a field read from a recording, a device register or a command-line flag.
enum class Source { manual, diagnostic, aircraftBoard };
struct Start {
    double agl,asl,heading,tas;
    bool stillAir;
};
struct Sample {
    uint64_t tick, endNs;
    double asl, heading, bank, pitch, tas;
    bool contact, stillAir, simulationOk;
    bool injectedFault{};
};
struct Reply {
    uint64_t sequence{}, boundaryNs{};
    bool settled{};
};
struct Finding {
    std::string_view reason{};
    uint64_t tick{};
    double value{};
};
struct Result {
    std::string_view status;
    Finding first;
    uint64_t samples;
};

inline double degrees(double angle) { return angle*(180./std::numbers::pi); }
inline constexpr uint64_t sampleCount=60*hz;
inline constexpr double headingLimit=5;
inline double westError(double heading) { return std::remainder(heading-270.,360.); }
inline Start initial(const Frame& f) {
    return {f.truth.agl_m,f.truth.altitude_m,degrees(f.truth.heading_rad),f.truth.airspeed_mps,
            f.wind.north_mps==0 && f.wind.east_mps==0 && f.wind.down_mps==0};
}
inline Sample observe(const Frame& f,uint64_t boundaryNs,bool ok,bool injectedFault=false) {
    const auto& t=f.truth;
    return {f.tick,boundaryNs,t.altitude_m,degrees(t.heading_rad),degrees(t.roll_rad),
            degrees(t.pitch_rad),t.airspeed_mps,f.clearance_m<=0 || t.agl_m<=0,
            f.wind.north_mps==0 && f.wind.east_mps==0 && f.wind.down_mps==0,
            ok && std::isfinite(f.clearance_m) && std::isfinite(t.agl_m),injectedFault};
}

class Scorer {
    static constexpr uint64_t count=sampleCount, period=5000000;
    Source source;
    double datum;
    Finding first{};
    uint64_t samples{};
    void fail(std::string_view reason,double value=0) {
        if (first.reason.empty()) first={reason,samples,value};
    }
public:
    Scorer(Source origin,Start s):source(origin),datum(s.asl) {
        // Only initialization gets an allowance for JSBSim's unit round-trip.
        if (!s.stillAir || !std::isfinite(s.asl) || !(std::abs(s.agl-300)<=1e-6) ||
            !(std::abs(s.tas-18)<=1e-6) || !(std::abs(westError(s.heading))<=1e-6))
            fail("initial conditions");
    }
    void sample(Sample s,Reply reply={}) {
        ++samples;
        if (samples>count) return fail("extra sample");
        if (s.tick!=samples || s.endNs!=samples*period) return fail("sample order or time");
        if (!s.simulationOk) return fail("simulation failure");
        if (source==Source::aircraftBoard &&
            (!reply.settled || reply.sequence!=samples || reply.boundaryNs!=s.endNs))
            return fail("missing or mismatched board reply");
        if (s.injectedFault) return fail("injected fault");
        if (!s.stillAir) return fail("wind");
        if (s.contact) return fail("contact");
        if (!std::isfinite(s.asl) || !std::isfinite(s.heading) || !std::isfinite(s.bank) ||
            !std::isfinite(s.pitch) || !std::isfinite(s.tas)) return fail("nonfinite reading");
        if (std::abs(s.asl-datum)>10) return fail("altitude deviation (m)",s.asl-datum);
        const auto error=westError(s.heading);
        if (std::abs(error)>headingLimit) return fail("heading error (deg)",error);
        if (std::abs(s.bank)>10) return fail("bank (deg)",s.bank);
        if (std::abs(s.pitch)>10) return fail("pitch (deg)",s.pitch);
        if (s.tas<14 || s.tas>24) return fail("true airspeed (m/s)",s.tas);
    }
    Result finish(bool cleanShutdown) const {
        auto issue=first;
        if (issue.reason.empty() && samples<count) issue={"missing sample",samples+1};
        if (issue.reason.empty() && !cleanShutdown) issue={"incomplete shutdown",samples};
        return {source!=Source::aircraftBoard ? "INELIGIBLE" :
                issue.reason.empty() ? "PASS" : "FAIL",issue,samples};
    }
};
}
