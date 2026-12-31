#include "prism.hpp"
#include "environment.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <ostream>
#include <stdexcept>

namespace albatross {
bool Prism::eligible(const Tape& src) {
    return src.frontMetres==0 && (usedSwitches(src,1)&front);
}
Prism::Prism(const Tape& src) {
    if (!eligible(src)) throw std::invalid_argument("Prism needs an unshifted recording with a gust front");
    spread_.resize(src.rows.size()+1);
    pairs_.resize(spread_.size());
    for (int i=0;i<count;++i) tapes_[i]={src.seed,{},src.drive,offset(i),src.legacyTernWing};
}
const Tape& Prism::tape(const Tape& src,int member) const {
    return member==centre ? src : tapes_.at(member);
}
const Frame* Prism::sample(const Tape& src,int member,size_t tick) const {
    const auto& rows=tape(src,member).rows;
    return tick && tick<=rows.size() ? &rows[tick-1].frame : nullptr;
}
double Prism::distance(const Truth& a,const Truth& b) {
    return std::hypot(berlin::east(a)-berlin::east(b),berlin::north(a)-berlin::north(b),
                      a.altitude_m-b.altitude_m);
}
void Prism::advance(const Tape& src,size_t steps) {
    while (running() && steps--) {
        auto& dst=tapes_[next_];
        if (!world_) {
            world_=std::make_unique<World>(dst.seed,dst.drive,dst.frontMetres,dst.legacyTernWing);
            dst.rows.reserve(src.rows.size());
        }
        const auto& original=src.rows.at(dst.rows.size());
        dst.rows.push_back({original.input,world_->advance(original.input)});
        const auto& row=dst.rows.back();
        changes_[next_].observe(original,row);
        if (!metre_[next_] && distance(original.frame.truth,row.frame.truth)>=1.)
            metre_[next_]=row.frame.tick;
        if (row.frame.clearance_m>=1. && dst.rows.size()<src.rows.size()) continue;
        world_.reset();
        if (++next_==centre) ++next_;
    }
    // The span is the largest separation of any two members still present.
    // Peak navigation uses the common prefix so it always shows all nine.
    if (!running() && !peak_) {
        peak_=1;
        for (size_t t=1;t<=src.rows.size();++t) {
            bool all=true;
            for (int i=0;i<count;++i) {
                auto* a=sample(src,i,t);
                if (!a) { all=false; continue; }
                for (int j=0;j<i;++j)
                    if (auto* b=sample(src,j,t)) {
                        double gap=distance(a->truth,b->truth);
                        if (gap>spread_[t]) {
                            spread_[t]=gap;
                            pairs_[t]={j,i};
                        }
                    }
            }
            maximum_=std::max(maximum_,spread_[t]);
            if (all && spread_[t]>spread_[peak_]) peak_=t;
        }
    }
}
void Prism::report(const Tape& src,std::ostream& out) const {
    if (running()) throw std::logic_error("Prism is still running");
    out<<"tick,offset_m,east_m,north_m,altitude_m,bank_deg,clearance_m,gap_to_reference_m,spread_m\n";
    out.precision(12);
    for (size_t tick=1;tick<=src.rows.size();++tick) {
        const auto& ref=src.rows[tick-1].frame.truth;
        for (int i=0;i<count;++i) if (auto* f=sample(src,i,tick)) {
            const auto& t=f->truth;
            out<<tick<<','<<offset(i)<<','<<berlin::east(t)<<','<<berlin::north(t)<<','<<t.altitude_m
               <<','<<t.roll_rad*180/std::numbers::pi<<','<<f->clearance_m<<','<<distance(t,ref)
               <<','<<spread_[tick]<<'\n';
        }
    }
    if (!out.flush()) throw std::runtime_error("Cannot write Prism report");
}
} // namespace albatross
