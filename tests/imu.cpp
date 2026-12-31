#include "sensor.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace albatross::imu;
constexpr Axes first{-26,-233,-79,260,10,-2220};
constexpr Axes second{4,-232,-79,259,9,-2221};
constexpr Axes extremes{-32768,32767,0,-1,255,-256};
using Frame = std::array<unsigned,13>;
constexpr Frame old_frame{3,255,230,255,23,255,177,1,4,0,10,247,84};
constexpr Frame new_frame{7,0,4,255,24,255,177,1,3,0,9,247,83};
constexpr Frame full_scale{3,128,0,127,255,0,0,255,255,0,255,255,0};

void check(bool value,const char* why) {
    if (!value) throw std::runtime_error(why);
}

// Portable pin stimulus. Change a conversion at any half-cycle of a frame.
Frame transfer(Sensor& s,int change=-1,unsigned count=104,unsigned command=0x80,
               bool simultaneousRelease=false) {
    Frame got{};
    for (unsigned i=0;i<count;++i) {
        const bool mosi = i<8 && ((command>>(7-i))&1);
        auto bit = s.pins(true,false,false,mosi);
        if (int(2*i)==change) s.publish(second);
        check(bit && s.pins(true,false,true,mosi)==bit,"MISO changed at sampling edge");
        if (int(2*i+1)==change) s.publish(second);
        check(s.pins(true,false,true,!mosi)==bit,"MOSI changed stable MISO");
        if (i<104) got[i/8] = (got[i/8]<<1) | unsigned(*bit);
        else check(!*bit,"Trailing data leaked");
        if (!simultaneousRelease || i+1<count) s.pins(true,false,false,mosi);
    }
    check(!s.pins(true,true,false,false),"MISO not released");
    return got;
}
}

int main() try {
    Sensor s;
    check(!s.ready() && transfer(s)==Frame{},"Unexpected startup data");
    for (int half=0;half<208;++half) {
        s.reset();
        s.publish(first);
        check(transfer(s,half)==old_frame && s.ready(),"Torn axes or lost publication");
        check(transfer(s)==new_frame && !s.ready(),"Deferred sample missing");
        auto stale = new_frame;
        stale[0] = 1;
        check(transfer(s)==stale && !s.ready(),"Repeated read counted as new");
    }
    // Final high -> both CS_n high and SCLK low in ONE settled snapshot.
    // The bits were sampled, but the selected falling edge was never seen.
    s.publish(first);
    check(transfer(s,-1,104,Sensor::read,true)==old_frame && s.ready(),
          "Simultaneous deselect consumed an unread conversion");
    check(transfer(s)==old_frame && !s.ready(),"Ordered retry did not acknowledge");
    s.publish(first);
    transfer(s,-1,104,Sensor::read,true);
    s.publish(second);
    check(transfer(s)==new_frame && !s.ready(),"Missed overlap after simultaneous deselect");

    for (unsigned length=1;length<104;++length) {
        s.publish(first);
        transfer(s,-1,length);
        check(s.ready() && transfer(s)==old_frame,"Short read consumed a sample");
    }
    s.publish(extremes);
    check(transfer(s)==full_scale,"Signed coding or byte order");
    s.publish(first);
    auto invalid = transfer(s,-1,104,0x81);
    check(invalid[0]==3 && s.ready(),"Bad opcode consumed data");
    for (unsigned i=1;i<13;++i) check(!invalid[i],"Unknown command leaked sample");
    transfer(s,-1,105);
    check(s.ready() && transfer(s)==old_frame,"Extra bit acknowledged");
    s.publish(first);
    s.pins(true,false,false,true);
    s.pins(true,false,true,true);
    check(!s.pins(false,false,true,true) && !s.ready(),"Reset did not release pins");
    s.pins(true,true,false,false);
    check(transfer(s)==Frame{},"Reset retained data");
    s.publish(first);
    s.publish(second);
    check(transfer(s)==new_frame,"Pending conversion replacement");
    check(transfer(s,80)[0]==1 && s.ready(),"Identical conversion lost");
    check(transfer(s)[0]==3,"Freshness depends on value equality");
    std::cout << "208 publication phases, 103 truncations, reset, overlap and signed limits passed\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
