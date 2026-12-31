// Unit fixtures only. No board execution or qualification evidence.
#include "first_breath.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace albatross::first_breath;
constexpr Start start{300,350,270,18,true};
Sample row(uint64_t i) {
    const double s=i%2 ? 1 : -1;
    return {i,i*5000000,350+10*s,270+5*s,10*s,-10*s,19+5*s,false,true,true};
}
Reply settled(Sample s) { return {s.tick,s.endNs,true}; }
void check(bool ok) {
    if (!ok) throw std::runtime_error("First Breath regression");
}
int main() try {
    for (auto src : {Source::aircraftBoard,Source::manual,Source::diagnostic}) {
        Scorer score(src,start);
        for (int i=1;i<=12000;++i) {
            Sample s=row(i);
            score.sample(s,settled(s));
            if (i==11999) check(score.finish(true).first.tick==12000);
        }
        check(score.finish(true).status==(src==Source::aircraftBoard ? "PASS" : "INELIGIBLE"));
        check(score.finish(false).first.reason=="incomplete shutdown");
        score.sample(row(12001),settled(row(12001)));
        check(score.finish(true).first.reason=="extra sample");
    }
    auto fail=[](Sample s,Reply reply,std::string_view why) {
        Scorer score(Source::aircraftBoard,start);
        score.sample(s,reply);
        score.sample(row(1),{});
        auto result=score.finish(true);
        check(result.first.tick==1 && result.status=="FAIL" && result.first.reason==why);
    };
    const auto good=settled(row(1));
    fail(row(1),{},"missing or mismatched board reply");
    fail(row(1),{1,5000001,true},"missing or mismatched board reply");
    fail(row(1),{2,5000000,true},"missing or mismatched board reply");
    fail(row(2),good,"sample order or time");
    auto s=row(1);
    ++s.endNs;
    fail(s,good,"sample order or time");
    for (int sign : {-1,1}) {
        s=row(1); s.asl=350+sign*10.00001; fail(s,good,"altitude deviation (m)");
        s=row(1); s.heading=-90+sign*5.00001; fail(s,good,"heading error (deg)");
        s=row(1); s.pitch=sign*10.00001; fail(s,good,"pitch (deg)");
        s=row(1); s.bank=sign*10.00001; fail(s,good,"bank (deg)");
        s=row(1); s.tas=19+sign*5.00001; fail(s,good,"true airspeed (m/s)");
    }
    s=row(1); s.simulationOk=false; fail(s,good,"simulation failure");
    s=row(1); s.injectedFault=true; fail(s,good,"injected fault");
    s=row(1); s.contact=true; fail(s,good,"contact");
    s=row(1); s.stillAir=false; fail(s,good,"wind");
    s=row(1); s.tas=std::numeric_limits<double>::quiet_NaN(); fail(s,good,"nonfinite reading");
    auto wrong=start; wrong.agl=350;
    check(Scorer(Source::aircraftBoard,wrong).finish(true).first.reason=="initial conditions");
    Scorer wrapped(Source::aircraftBoard,start);
    s=row(1); s.heading=-90; wrapped.sample(s,good);
    check(wrapped.finish(true).first.tick==2);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
