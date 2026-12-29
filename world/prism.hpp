#pragma once
#include "investigation.hpp"
#include <iosfwd>

namespace albatross {
// Eight counterfactuals and the immutable zero-offset reference. Advance
// in bounded slices on the world thread, keeping only one extra FDM alive.
class Prism {
public:
    static constexpr int count=9, centre=4;
    static constexpr int offset(int member) { return 6*(member-centre); }
    static bool eligible(const Tape&);
    explicit Prism(const Tape&);
    bool running() const { return next_<count; }
    int completed() const { return next_-(next_>centre); }
    void advance(const Tape&,size_t steps);
    const Tape& tape(const Tape&,int member) const;
    const Frame* sample(const Tape&,int member,size_t tick) const;
    const Differences& first(int member) const { return changes_.at(member); }
    size_t widestTick() const { return peak_; }
    size_t metre(int member) const { return metre_.at(member); }
    double maxSpread() const { return maximum_; }
    std::array<int,2> pair(size_t tick) const { return pairs_.at(tick); }
    double spread(size_t tick) const { return spread_.at(tick); }
    static double distance(const Truth&,const Truth&);
    void report(const Tape&,std::ostream&) const;
private:
    std::array<Tape,count> tapes_{};
    std::array<Differences,count> changes_{};
    std::array<size_t,count> metre_{};
    std::vector<std::array<int,2>> pairs_;
    double maximum_{};
    std::unique_ptr<World> world_;
    std::vector<double> spread_;
    size_t peak_{};
    int next_{};
};
} // namespace albatross
