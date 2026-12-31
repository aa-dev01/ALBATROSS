#include "fixture.hpp"

using namespace albatross::pressure::fixture;

int sc_main(int argc,char** argv) try {
    require(argc==4,"pressure-bench MODEL PLUGIN [shared-]clean|silent|stretch|held");
    const std::string_view mode = argv[3];
    sc_set_time_resolution(1,SC_PS);
    Bench bench("pressure",argv[1],argv[2],mode);
    std::cout << "ps,event,value\n";
    sc_start(SC_ZERO_TIME);
    while (sc_pending_activity_at_current_time()) sc_start(SC_ZERO_TIME);
    bench.bus.cold_start();
    const sc_time limit(33,SC_MS);
    while (!bench.done && sc_time_stamp()<limit) {
        sc_start(limit-sc_time_stamp());
        while (sc_pending_activity_at_current_time()) sc_start(SC_ZERO_TIME);
        bench.bus.devices.drain_due();
    }
    require(bench.done,"Incomplete pressure trial");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
