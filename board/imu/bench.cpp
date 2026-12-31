#include "fixture.hpp"

using namespace albatross::imu::fixture;

namespace {
Axes receive() {
    Axes a;
    for (auto& code : a)
        require(bool(std::cin >> code),"Expected a signed 16-bit code");
    return a;
}

void stream(Bench& bench) {
    auto& events = bench.events;
    sc_start(5,SC_MS);
    bench.check_idle();
    require(events.str()=="0,drdy,0;","Unexpected startup activity");
    std::cout << "READY " << sc_time_stamp().value() << std::endl;
    for (unsigned tick=1;tick<=bench.windows;++tick) {
        std::string request;
        require(bool(std::getline(std::cin,request)),"Missing conversion request");
        std::istringstream input(request);
        std::string number,op;
        require(bool(input>>number>>op) && number==std::to_string(tick),"Out-of-order conversion");
        events.str("");
        if (op=="IMU") {
            Axes axes;
            std::string canonical = number+" IMU";
            for (auto& code : axes) {
                require(bool(input>>code),"Invalid conversion");
                canonical += " "+std::to_string(code);
            }
            require(request==canonical,"Malformed conversion");
            bench.publish(axes);
        } else {
            require(request==number+" EMPTY","Invalid empty window");
        }
        // The last read has to drain, but do not grant another world step.
        sc_start(tick==bench.windows ? sc_time(10,SC_US) : sc_time(5,SC_MS));
        bench.check_idle();
        require(bench.samples==104*tick && bench.rx_edges==13*tick,"Missing read");
        std::cout << tick << ' ' << sc_time_stamp().value() << ' ' << events.str() << std::endl;
    }
    require(bench.done,"Incomplete stream");
}
}

int sc_main(int argc,char** argv) try {
    require(argc==4 || argc==5,"imu-bench MODEL PLUGIN MODE [count]");
    const std::string_view mode = argv[3];
    // The pinned bridge takes 20 ns from the first request to selection.
    const unsigned start = mode=="before" ? 5003000 : mode=="at" ? 5009980 :
                           mode=="after" ? 5011000 : mode=="during" || mode=="missed" ? 5008000 : 0;
    const bool streaming = mode=="full" || mode=="park";
    require((streaming && argc==5) || (start && argc==4),"Unknown trial");
    const int count = streaming ? std::stoi(argv[4]) : 0;
    require(!streaming || (count>=1 && count<=2000 && std::to_string(count)==argv[4]),"Bad count");
    sc_set_time_resolution(1,SC_PS);
    Bench bench("bench",argv[1],argv[2],start,count,mode=="park");
    if (!streaming) std::cout << "ps,event,value\n";
    sc_start(SC_ZERO_TIME);
    while (sc_pending_activity_at_current_time()) sc_start(SC_ZERO_TIME);
    bench.spi.cold_start();
    if (streaming) {
        stream(bench);
        return 0;
    }
    sc_start(10,SC_US);
    require(sc_time_stamp()==sc_time(10,SC_US),"First publication boundary");
    bench.publish(receive());
    sc_start(5,SC_MS);
    require(sc_time_stamp()==sc_time(5010,SC_US),"Second publication boundary");
    bench.record("boundary",!bench.spi.cs.binary());
    require(!bench.spi.cs.binary()==(mode=="during" || mode=="missed"),"Wrong hold position");
    if (mode!="missed") bench.publish(receive());
    sc_start(30,SC_US);
    require(bench.done,"Timeout");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
