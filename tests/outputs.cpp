#include <albatross/tern_outputs.hpp>
#include <iostream>
#include <stdexcept>

using albatross::Outputs;
void check(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}

// All five test widths equal 1,600 us. Their falling edges coincide.
void frame(Outputs& o,int end,int absent=-1) {
    o.until(end-1600);
    for (int i=0;i<5;++i) if (i!=absent) check(o.edge(i,true),"rise");
    o.until(end);
    for (int i=0;i<5;++i) if (i!=absent) check(o.edge(i,false),"fall");
}

// One stale channel, four with fresh widths. No deadline before 45 ms.
// A caller can stop just before processing the boundary or settle it first.
Outputs singleDeadline(unsigned stale) {
    Outputs o(true);
    o.until(20000);
    for (unsigned i=0;i<5;++i) if (i!=stale) check(o.pulse(i,1500),"fresh width");
    return o;
}

void checkBoundaries() {
    unsigned cases=0;
    for (unsigned stale=0;stale<5;++stale) for (bool inclusive:{false,true}) {
        for (int delta:{-1,0,1}) for (int width=999;width<=2001;++width) {
            auto o=singleDeadline(stale);
            const int end=45000+delta;
            o.until(end-width);
            check(o.edge(stale,true),"missing rise");
            o.until(end,inclusive);
            const bool validWidth=width>=1000 && width<=2000;
            const bool survives=delta<0 && validWidth;
            check(o.edge(stale,false)==survives,"fall admitted across trip or outside width");
            check(o.armed()==(delta<0),"incorrect state immediately after fall");
            o.until(50000);
            check(o.armed()==survives && o.valid()==survives,"trip lost across grant");
            check((o.actual().position(4)>0)==survives,"wrong motor after crossing");
            if (!survives) {
                check(!o.enable(),"stale enable");
                frame(o,60000);
                check(o.valid() && !o.armed(),"automatic restart after loss");
                check(o.enable(),"fresh enable rejected");
            }
            ++cases;
        }
        auto enable=singleDeadline(stale);
        enable.until(45000,inclusive);
        check(!enable.enable() && !enable.armed(),"enable beat deadline");

        auto deck=singleDeadline(stale);
        deck.until(45000,inclusive);
        check(deck.pulse(stale,1500) && !deck.armed() && !deck.valid(),"deck width beat deadline");
        check(deck.actual().position(4)==0,"power retained on deck");

        auto rising=singleDeadline(stale);
        rising.until(45000,inclusive);
        check(rising.edge(stale,true) && !rising.armed(),"rise beat deadline");
        rising.until(46500);
        check(rising.edge(stale,false) && !rising.armed(),"post-trip pulse lost");
    }
    check(cases==30090,"incomplete deadline sweep");
    std::cout << cases << " edge cases across the 45 ms deadline\n";
}

int main() try {
    checkBoundaries();
    Outputs cold;
    check(!cold.valid() && !cold.armed() && !cold.enable(),"unarmed reset");
    for (int i=0;i<5;++i) check(cold.actual().position(i)==0,"reset travel");
    frame(cold,20000);
    cold.until(25000);
    check(cold.valid() && cold.actual().position(4)==0,"power without enable");
    check(cold.enable(),"fresh enable");
    cold.until(30000);
    check(cold.actual().position(4)==.00625,"motor slew");
    cold.reset();
    check(!cold.valid() && !cold.armed() && cold.actual().position(4)==0,"reset under power");
    cold.until(40000);
    check(cold.actual().position(0)==0,"return to centre");

    for (int missing=0;missing<5;++missing) {
        Outputs o(true);
        frame(o,20000);
        frame(o,40000,missing);
        frame(o,60000,missing);
        o.until(64999);
        check(o.valid() && o.armed(),"premature trip");
        const auto right=o.actual().position(2);
        o.until(65000,false);
        check(o.armed(),"right boundary processed early");
        o.until(65000);
        check(!o.valid() && !o.armed() && !o.enable(),"45 ms trip");
        check(o.actual().position(4)==0,"power not cut");
        o.until(70000);
        check(o.actual().position(2)<right,"surface did not return");
        frame(o,80000);
        o.until(85000);
        check(o.valid() && !o.armed() && o.actual().position(4)==0,"automatic rearm");
        check(o.enable(),"explicit re-enable");
        o.until(90000);
        check(o.actual().position(4)==.00625,"re-enable slew");
    }
    for (int width : {999,1000,2000,2001}) {
        Outputs o(true);
        o.until(5000);
        o.edge(2,true);
        o.until(5000+width);
        check(o.edge(2,false)==(width>=1000 && width<=2000),"inclusive width");
    }
    Outputs tie(true);
    tie.until(43500);
    tie.edge(4,true);
    tie.until(45000);
    check(!tie.edge(4,false) && !tie.armed(),"loss must precede coincident falling edge");
    Outputs invalid(true);
    frame(invalid,20000);
    frame(invalid,40000,1);
    invalid.until(41000);
    invalid.edge(1,true);
    invalid.until(44000);
    check(!invalid.edge(1,false),"oversized accepted");
    frame(invalid,60000,1);
    invalid.until(65000);
    check(!invalid.armed(),"invalid pulse refreshed deadline");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
