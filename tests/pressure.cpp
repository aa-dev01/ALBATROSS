#include "sensor.hpp"
#include <iostream>
#include <stdexcept>
#include <vector>

using albatross::pressure::Sensor;
namespace {
void check(bool value,const char* why) {
    if (!value) throw std::runtime_error(why);
}

// Resolve the two open-drain outputs after every controller transition.
struct Bus {
    Sensor p, b;
    Bus(unsigned first=Sensor::pitot,unsigned second=Sensor::barometer) : p(first), b(second) {}
    bool low{};
    bool line(bool clock,bool data) {
        const bool input = data && !low;
        const bool pitot = p.pins(clock,input), baro = b.pins(clock,input);
        check(!(pitot && baro),"Two responders");
        low = pitot || baro;
        const bool resolved = data && !low;
        if (input!=resolved) {
            check(p.pins(clock,resolved)==pitot && b.pins(clock,resolved)==baro,"Unsettled SDA");
        }
        return resolved;
    }
    void start() {
        check(line(true,true),"Busy bus");
        line(true,false);
        line(false,false);
    }
    void stop() {
        line(false,false);
        line(true,false);
        check(line(true,true),"Failed STOP");
    }
    bool bit(bool value) {
        line(false,value);
        const auto result = line(true,value);
        line(false,value);
        return result;
    }
    bool send(unsigned byte) {
        for (int n=7;n>=0;--n) {
            const bool v = byte & (1u<<n);
            check(bit(v)==v,"Data collision");
        }
        return !bit(true);
    }
    std::vector<unsigned> read(unsigned address,unsigned size,int update=-1) {
        start();
        check(send(address*2) && send(0),"Missing write address or pointer ACK");
        start();
        check(send(address*2+1),"Missing read ACK");
        std::vector<unsigned> frame;
        for (unsigned i=0;i<size;++i) {
            unsigned byte = 0;
            for (unsigned j=0;j<8;++j) {
                if (int(i*8+j)==update)
                    check(p.publish(0x402) && b.publish(0x5ef00),"Publication failed");
                byte = 2*byte+bit(true);
            }
            frame.push_back(byte);
            const bool final = i+1==size;
            check(bit(final)==final,"Device drove the controller ACK");
        }
        stop();
        return frame;
    }
};
}

int main() try {
    using Frame = std::vector<unsigned>;
    Bus bus;
    constexpr auto pitot = Sensor::pitot, baro = Sensor::barometer;
    check(bus.read(pitot,3)==Frame{0,0,0} && bus.read(baro,4)==Frame{0,0,0,0},"Unexpected startup");
    check(bus.p.publish(-32768) && bus.b.publish(0xfffff),"Rejected limits");
    check(!bus.p.publish(-32769) && !bus.p.publish(32768) &&
          !bus.b.publish(-1) && !bus.b.publish(0x100000),"Accepted out-of-range code");
    check(bus.read(pitot,5)==Frame{1,128,0,255,255},"Signed or overlong read");
    check(bus.read(baro,4)==Frame{1,15,255,255},"Static width");
    for (int n=0;n<32;++n) {
        bus.p.publish(0x3ff);
        bus.b.publish(0x5eefe);
        check(bus.read(baro,4,n)==Frame{1,5,238,254},"Torn static conversion");
        check(bus.read(baro,4)==Frame{1,5,239,0},"Lost static conversion");
        if (n<24) {
            bus.p.publish(0x3ff);
            check(bus.read(pitot,3,n)==Frame{1,3,255},"Torn differential conversion");
            check(bus.read(pitot,3)==Frame{1,4,2},"Lost differential conversion");
        }
    }
    bus.start();
    check(!bus.send(0x7e),"Unknown device answered");
    bus.stop();
    bus.start();
    check(bus.send(pitot*2) && !bus.send(1),"Unexpected pointer accepted");
    bus.stop();
    bus.p.silence(true);
    bus.start();
    check(!bus.send(pitot*2),"Silent sensor answered");
    bus.stop();
    check(bus.read(baro,1)==Frame{1},"Short static read failed");
    check(bus.read(baro,4)==Frame{1,5,239,0},"Short read changed next sample");
    bus.p.reset();
    check(bus.read(pitot,3)==Frame{0,0,0},"Reset kept stale measurement");
    Bus extra(Sensor::compass,Sensor::battery);
    check(extra.p.publish(0x8000ffff7fffLL) && extra.b.publish(0xffff8000LL),"Rejected full width");
    check(!extra.p.publish(1LL<<48) && !extra.b.publish(1LL<<32),"Truncated a long payload");
    check(extra.read(Sensor::compass,8)==Frame{1,128,0,255,255,127,255,255},"Signed field or overread");
    check(extra.read(Sensor::battery,5)==Frame{1,255,255,128,0},"Signed battery current");
    check(extra.b.publish(0x56b805cd) &&
          extra.read(Sensor::battery,5)==Frame{1,86,184,5,205},"Battery conversion stayed stale");
    std::cout << "Pressure devices, 56 publication positions and isolation checked\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
