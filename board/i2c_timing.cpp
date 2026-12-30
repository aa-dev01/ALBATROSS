// Fixed host stimulus on the lab's stock I2C controller and register device.
// Measure the actual resolved SCL edges. No Tern device or guest is present.
#include "i2c/engine.hpp"
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace sc_core;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

struct Timing : sc_module {
    sc_clock clk{"clk",sc_time(10,SC_NS)};
    sc_signal<bool> reset_n{"reset_n"};
    vzlab::i2c::Engine bus;
    tlm_utils::simple_initiator_socket<Timing> host{"host"};
    unsigned divider, timeout;
    bool done{}, observing{};
    std::vector<uint64_t> rises;
    unsigned bits{};

    SC_HAS_PROCESS(Timing);
    Timing(sc_module_name name,const char* model,const char* device,unsigned div,unsigned limit)
        : sc_module(name),bus("i2c",model,device),divider(div),timeout(limit) {
        bus.clk(clk);
        bus.reset_n(reset_n);
        host.bind(bus.bridge.tgt_socket);
        SC_THREAD(run);
        SC_METHOD(sample);
        sensitive << bus.scl.changed_event();
        dont_initialize();
    }
    void sample() {
        if (observing && bus.scl.binary()) {
            rises.push_back(sc_time_stamp().value());
            bits = bits*2 + bus.sda.binary();
        }
    }
    uint32_t access(tlm::tlm_command op,unsigned reg,uint32_t word=0) {
        tlm::tlm_generic_payload tx;
        tx.set_command(op);
        tx.set_address(reg);
        tx.set_data_ptr(reinterpret_cast<unsigned char*>(&word));
        tx.set_data_length(sizeof(word));
        tx.set_streaming_width(sizeof(word));
        sc_time delay = SC_ZERO_TIME;
        host->b_transport(tx,delay);
        require(tx.is_response_ok() && delay==SC_ZERO_TIME,"Bad AXI completion");
        return word;
    }
    unsigned get(unsigned reg) { return access(tlm::TLM_READ_COMMAND,reg); }
    void put(unsigned reg,unsigned word) { access(tlm::TLM_WRITE_COMMAND,reg,word); }

    void command(unsigned op,unsigned expected=0,bool expired=false) {
        const auto start = sc_time_stamp().value();
        rises.clear();
        bits = 0;
        observing = op>=I2C_WRITE;
        put(I2C_COMMAND,op);
        unsigned status;
        do {
            status = get(I2C_STATUS);
        } while (status&I2C_BUSY);
        observing = false;
        const auto stop = sc_time_stamp().value();
        const auto error = get(I2C_ERROR);
        const auto count = get(I2C_COUNT);
        std::cout << start << ',' << stop << ',' << op << ',' << status << ',' << error
                  << ',' << count << ',' << bits << ',' << rises.size();
        std::cout << ',';
        for (size_t i=0;i<rises.size();++i) {
            if (i) std::cout << ' ';
            std::cout << rises[i];
        }
        std::cout << '\n';
        if (expired) {
            // Four periodic rises, then an early release when the timeout fires.
            require(status==I2C_FAILED && error==I2C_ERR_TIMEOUT && count==0 &&
                    rises.size()==5 && bits==0x15 && rises[4]-rises[3]==5970000,"Expected timeout in first address");
            return;
        }
        require(status==(I2C_DONE | (op==I2C_STOP ? 0u : I2C_ACTIVE)) && !error,"Bad command");
        if (op>=I2C_WRITE) {
            require(rises.size()==9 && bits==2*expected+(op==I2C_READ_NACK),"Wrong pin data");
            if (op!=I2C_WRITE) require(get(I2C_RX)==expected,"Wrong RX data");
        }
    }
    void run() {
        wait(40,SC_NS);
        reset_n = true;
        wait(100,SC_NS);
        require(get(I2C_TIMEOUT)==4096 && get(I2C_COUNT)==0,"Bad reset");
        put(I2C_DIVIDER,divider);
        if (timeout!=4096) put(I2C_TIMEOUT,timeout);
        require(get(I2C_TIMEOUT)==timeout && get(I2C_DIVIDER)==divider,"Bad settings");
        const bool expired = divider==499 && timeout==4096;
        // Repeated START and a register pointer for each candidate payload size.
        unsigned completed = 0;
        for (unsigned length : {3,4,7,5}) {
            command(I2C_START);
            put(I2C_TX,0xa4);
            command(I2C_WRITE,0xa4,expired);
            if (expired) break;
            for (unsigned i=1;i<9;++i)
                require(rises[i]-rises[i-1]==20000ull*(divider+1),"Address clock changed");
            put(I2C_TX,0);
            command(I2C_WRITE,0);
            command(I2C_START);
            put(I2C_TX,0xa5);
            command(I2C_WRITE,0xa5);
            for (unsigned i=0;i<length;++i)
                command(i+1==length ? I2C_READ_NACK : I2C_READ_ACK,i==0 ? 0xa7 : i==1 ? 1 : i*17+3);
            command(I2C_STOP);
            completed += 3+length;
            require(get(I2C_COUNT)==completed && bus.scl.binary() && bus.sda.binary(),"Unsettled bus");
        }
        done = true;
        sc_pause();
    }
};
}

int sc_main(int argc,char** argv) try {
    require(argc==4,"i2c-timing MODEL DEVICE fast|slow|extended");
    const std::string_view mode = argv[3];
    require(mode=="fast" || mode=="slow" || mode=="extended","Bad case");
    sc_set_time_resolution(1,SC_PS);
    Timing probe("probe",argv[1],argv[2],mode=="fast" ? 124 : 499,mode=="extended" ? 16384 : 4096);
    std::cout << "request_ps,terminal_poll_ps,op,status,error,count,bits,n,rises_ps\n";
    sc_start(SC_ZERO_TIME);
    while (sc_pending_activity_at_current_time()) sc_start(SC_ZERO_TIME);
    probe.bus.cold_start();
    // The device host pauses at timer deadlines, including clock stretching.
    const sc_time limit(5,SC_MS);
    while (!probe.done && sc_time_stamp()<limit) {
        sc_start(limit-sc_time_stamp());
        while (sc_pending_activity_at_current_time()) sc_start(SC_ZERO_TIME);
        probe.bus.devices.drain_due();
    }
    require(probe.done,"Incomplete timing trial");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
