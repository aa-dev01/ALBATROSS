#pragma once
#include <albatross/tern_actuators.hpp>
#include <array>
#include <cstdint>
#include <algorithm>
#include <stdexcept>

namespace albatross {
// World-side receiver and power interlock for the simulated servos and ESC.
// Times are integer microseconds. No flight decisions or pin generator.
class Outputs {
    static constexpr int limit=45000;
    static constexpr std::array<int,5> safe{1500,1500,1500,1500,1000};
    std::array<int64_t,5> last{},start{};
    std::array<int,5> width=safe;
    int64_t now{};
    bool bothAilerons;
    bool enabled{},healthy{};
    TernActuators motion;

    void travel(int64_t end,bool jam,bool lag) {
        while (now<end) {
            const int us=std::min<int64_t>(5000,end-now);
            for (unsigned i=0;i<5;++i) {
                const int target=healthy && (i!=4 || enabled) ? width[i] : safe[i];
                const bool affected=i==2 || (bothAilerons && i==1);
                motion.advance(i,0,target,jam && affected,lag && affected,us);
            }
            now+=us;
        }
    }
public:
    explicit Outputs(bool airborne=false,bool both=false):bothAilerons(both) {
        start.fill(-1);
        if (airborne) {
            enabled=healthy=true;
            width[4]=1300;
        } else {
            last.fill(-1);
            motion.motorOff();
        }
    }
    void reset() {
        last.fill(-1);
        start.fill(-1);
        width=safe;
        healthy=enabled=false;
        motion.motorOff();
    }
    void until(int64_t end,bool inclusive=true,bool jam=false,bool lag=false) {
        if (end<now) throw std::invalid_argument("Output clock reversed");
        if (healthy) {
            const auto oldest=*std::min_element(last.begin(),last.end());
            const auto age=end-oldest;
            if (age>limit || (inclusive && age==limit)) {
                travel(oldest+limit,jam,lag);
                // Discard all stale targets. A coincident falling edge cannot
                // prevent expiry. Re-enable requires a fresh complete set.
                reset();
            }
        }
        travel(end,jam,lag);
    }
    // A half-open grant can leave an expiry pending at now. Settle it
    // before ANY event, even when the caller resumes directly with an
    // edge instead of requesting an inclusive advance to the same time.
    bool enable() {
        until(now);
        if (!healthy) return false;
        enabled=true;
        return true;
    }
    bool edge(unsigned channel,bool high) {
        if (channel>=5) throw std::invalid_argument("Invalid output channel");
        until(now);
        auto& rise=start[channel];
        if (high) {
            // A second rise invalidates the partial pulse.
            if (rise>=0) { rise=-1; return false; }
            rise=now;
            return true;
        }
        const auto us=rise<0 ? 0 : now-rise;
        rise=-1;
        return pulse(channel,us);
    }
    // The pilot deck already knows each width at its scheduled falling edge.
    bool pulse(unsigned channel,int64_t us) {
        if (channel>=5) throw std::invalid_argument("Invalid output channel");
        until(now);
        if (us<1000 || us>2000) return false;
        width[channel]=us;
        last[channel]=now;
        const auto oldest=*std::min_element(last.begin(),last.end());
        healthy=oldest>=0 && now-oldest<limit;
        return true;
    }
    bool armed() const { return enabled; }
    bool valid() const { return healthy; }
    const TernActuators& actual() const { return motion; }
};
}
