#pragma once

// Only the two diagnostic targets record these wall times. The regular
// drivers have no clock reads or branches for this breakdown.
#ifdef ALB_COSTS
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <ostream>
#include <vector>

namespace cost {
using Timer = std::chrono::steady_clock;
enum Bin { dispatch, service, align, fence, settle, model, trace, send, receive, poll, world, count };
constexpr std::array names{"dispatch","service","align","fence","settle","model","trace",
                           "send","receive","poll","world"};
static_assert(names.size() == count);

// One clock owner per process. SystemC may yield while a scope is active.
// Nested work gets its own bucket, e.g. model evaluations during alignment.
struct Ledger {
    struct Sample { Timer::duration time{}; uint64_t calls{}; };
    std::array<Sample, count> bins{};
    Bin current = dispatch;
    Timer::time_point begin{}, last{};

    struct Edge { uint64_t ns, ar, r, aw, w, b; };
    std::vector<Edge> edges;
    void sample(Edge e) {
        // Cumulative accepted handshakes at the rising edge, including
        // the seven edges around each 5 ms boundary (four at the stop).
        constexpr uint64_t period = 5'000'000;
        if (e.ns >= period - 30 && (e.ns + 30) % period <= 60)
            edges.push_back(e);
    }
    void start() {
        begin = last = Timer::now();
        ++bins[current].calls;
    }
    void change(Bin next, bool entering = true) {
        if (begin == Timer::time_point{}) return;
        auto at = Timer::now();
        bins[current].time += at - last;
        last = at;
        current = next;
        if (entering) ++bins[current].calls;
    }
    void finish(std::ostream& log) {
        using namespace std::chrono;
        change(dispatch, false);
        log << "COST total_ns=" << duration_cast<nanoseconds>(last-begin).count() << '\n';
        begin = {};
        for (auto e : edges)
            log << "EDGE ns=" << e.ns << " ar=" << e.ar << " r=" << e.r
                << " aw=" << e.aw << " w=" << e.w << " b=" << e.b << '\n';
        for (size_t i = 0; i < count; ++i)
            log << "COST " << names[i] << " calls=" << bins[i].calls
                << " ns=" << duration_cast<nanoseconds>(bins[i].time).count() << '\n';
    }
};
inline Ledger ledger;
struct Scope {
    Bin parent = ledger.current;
    explicit Scope(Bin bin) { ledger.change(bin); }
    ~Scope() {
        const auto error = errno; // retain recv/send errors through the timer
        ledger.change(parent, false);
        errno = error;
    }
};
} // namespace cost
#define ALB_SCOPE(bin) cost::Scope cost_scope_##bin(cost::bin)
#define ALB_PHASE(bin) cost::ledger.change(cost::bin)
#define ALB_EDGE(ns) cost::ledger.sample({ns, ar, r, aw, w, b})
#define ALB_START() cost::ledger.start()
#define ALB_FINISH(log) cost::ledger.finish(log)
#else
#define ALB_SCOPE(bin) ((void)0)
#define ALB_PHASE(bin) ((void)0)
#define ALB_EDGE(ns) ((void)0)
#define ALB_START() ((void)0)
#define ALB_FINISH(log) ((void)0)
#endif
