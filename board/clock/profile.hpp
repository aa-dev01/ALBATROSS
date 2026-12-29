#pragma once
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <ostream>

// Optional host measurements for an uninterrupted polling run only.
// Between callbacks the CPU executes and the transport returns/dispatches
// the two messages. Neither duration represents pure socket overhead.
class Gp0Profile {
    using Clock = std::chrono::steady_clock;
    const bool enabled = std::getenv("ALB_PROFILE_GP0") != nullptr;
    Clock::time_point start{}, previous{};
    Clock::duration inside{}, between{};
    uint64_t count{};

  public:
    void enter() {
        if (!enabled) return;
        start = Clock::now();
        if (count) between += start - previous;
    }
    void leave() {
        if (!enabled) return;
        previous = Clock::now();
        inside += previous - start;
        ++count;
    }
    void report(std::ostream& log) const {
        using namespace std::chrono;
        if (enabled)
            log << "PROFILE transfers=" << count << " service_ns=" << duration_cast<nanoseconds>(inside).count()
                << " gap_ns=" << duration_cast<nanoseconds>(between).count() << '\n';
    }
};
