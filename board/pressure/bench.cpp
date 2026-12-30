// Fixed host stimulus. Two independent plugin instances share the stock
// controller's resolved I2C lines. The guest and aircraft PL are absent.
#include "port.hpp"
#include "sensor.hpp"
#include "i2c/engine.hpp"
#include <array>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace sc_core;
using namespace albatross::pressure;
void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
void log_event(const char* key,unsigned value) {
    std::cout << sc_time_stamp().value() << ',' << key << ',' << value << '\n';
}

struct Bench : sc_module {
    sc_clock clk{"clk",sc_time(10,SC_NS)};
    sc_signal<bool> reset_n{"reset_n"};
    vzlab::i2c::Engine bus;
    tlm_utils::simple_initiator_socket<Bench> host{"host"};
    const Port* port{};
    std::array<void*,2> device{};
    std::string_view mode;
    std::array<int,6> codes{};
    bool done{}, receiving{};
    unsigned received{};

    SC_HAS_PROCESS(Bench);
    Bench(sc_module_name name,const char* model,const char* plugin,std::string_view trial)
        : sc_module(name),bus("i2c",model,plugin),mode(trial) {
        bus.clk(clk);
        bus.reset_n(reset_n);
        host.bind(bus.bridge.tgt_socket);
        // The lab graph is ordered SCL, RESET_n, SDA. Its default device is the pitot.
        constexpr auto rights = VZLAB_READ|VZLAB_SUBSCRIBE|VZLAB_DRIVE;
        const auto id = bus.devices.add(plugin,"barometer",{
            {"reset_n",vzlab::NetId::reset_n,VZLAB_READ|VZLAB_SUBSCRIBE},
            {"scl",static_cast<vzlab::NetId>(0),rights,VZLAB_OPEN_DRAIN},
            {"sda",static_cast<vzlab::NetId>(2),rights,VZLAB_OPEN_DRAIN}});
        port = static_cast<const Port*>(bus.devices.library(0).extension(port_id));
        device = {bus.devices.instance(0),bus.devices.instance(id)};
        require(port && id==1 && device[0]!=device[1],"Pressure devices unavailable");
        std::string line,expected;
        require(bool(std::getline(std::cin,line)) && std::cin.peek()==EOF,"Expected one conversion tape");
        std::istringstream input(line);
        for (unsigned i=0;i<codes.size();++i) {
            int& code = codes[i];
            require(bool(input>>code),"Missing conversion");
            require(i%2 ? code>=0 && code<=0xfffff : code>=-32768 && code<=32767,"Invalid code");
            if (i) expected += ' ';
            expected += std::to_string(code);
        }
        require(line==expected,"Malformed conversion tape");
        SC_THREAD(run);
        SC_THREAD(conversions);
        SC_METHOD(lines);
        sensitive << bus.scl.changed_event() << bus.sda.changed_event();
        dont_initialize();
        SC_METHOD(axi);
        sensitive << clk.posedge_event();
        dont_initialize();
    }
    void lines() {
        if (reset_n.read()) log_event("wire",2*bus.scl.binary()+bus.sda.binary());
    }
    void axi() {
        const auto& p = bus.pins;
        if (p.arvalid.read() && p.arready.read()) {
            require(!receiving,"Overlapping receive");
            receiving = p.araddr.read().to_uint()==I2C_RX;
        }
        if (receiving && p.rvalid.read() && p.rready.read()) {
            require(!p.rresp.read().to_uint(),"AXI error");
            log_event("axi",p.rdata.read().to_uint());
            receiving = false;
            ++received;
        }
    }
    void at(unsigned us) {
        const sc_time target(us,SC_US);
        require(target>sc_time_stamp(),"Missed fixture event");
        wait(target-sc_time_stamp());
    }
    void conversions() {
        // Local zero is flight time 1.998 s. Preload the two prior conversions
        // after checking the empty power-up response. Later updates are 10 ms apart.
        for (unsigned i=0;i<codes.size();++i) {
            if (i!=1) at(i==0 ? 500 : 2000+(i-2)*10000);
            require(bus.devices.idle() && port->publish(device[i%2],codes[i]),"Invalid conversion");
            log_event(i%2 ? "static" : "pitot",i%2 ? codes[i] : uint16_t(codes[i]));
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
    unsigned command(unsigned op) {
        log_event("op",op);
        put(I2C_COMMAND,op);
        unsigned status;
        do {
            status = get(I2C_STATUS);
        } while (status&I2C_BUSY);
        log_event("status",status);
        const auto error = get(I2C_ERROR);
        log_event("error",error);
        log_event("count",get(I2C_COUNT));
        const unsigned success = I2C_DONE | (op==I2C_STOP ? 0u : I2C_ACTIVE);
        require(status==(error ? I2C_FAILED : success),"Unexpected terminal state");
        return error;
    }
    unsigned write(unsigned byte) {
        put(I2C_TX,byte);
        return command(I2C_WRITE);
    }
    unsigned burst(unsigned address) {
        if (auto e = command(I2C_START)) return e;
        if (auto e = write(address<<1)) return e;
        if (auto e = write(0)) return e;
        if (auto e = command(I2C_START)) return e;
        if (auto e = write((address<<1)|1)) return e;
        const unsigned n = address==Sensor::pitot ? 3 : 4;
        for (unsigned i=0;i<n;++i) {
            if (auto e = command(i+1==n ? I2C_READ_NACK : I2C_READ_ACK)) return e;
            const unsigned before = received;
            const auto value = get(I2C_RX);
            require(received==before+1 && !receiving,"Missing RX handshake");
            log_event("rx",value);
        }
        return command(I2C_STOP);
    }
    void read(unsigned us,unsigned address,unsigned expected=0) {
        at(us);
        log_event("read",address);
        const auto error = burst(address);
        log_event("end",error);
        require(error==expected,"Unexpected burst outcome");
        if (!error) require(bus.scl.binary() && bus.sda.binary(),"Bus not released");
    }
    void run() {
        constexpr auto pitot = Sensor::pitot, baro = Sensor::barometer;
        wait(40,SC_NS);
        reset_n = true;
        wait(100,SC_NS);
        require(get(I2C_TIMEOUT)==4096 && get(I2C_COUNT)==0,"Bad reset");
        put(I2C_DIVIDER,124);
        require(get(I2C_DIVIDER)==124 && bus.scl.binary() && bus.sda.binary(),"Bad idle");
        read(10,pitot);
        read(210,baro);
        read(560,baro);
        read(800,pitot);
        const bool held = mode=="held", silent = mode=="silent";
        const unsigned delay = held ? 10700 : mode=="stretch" ? 15 : 0;
        require(port->fault(device[0],silent,uint64_t(delay)*1000000),"Could not arm fault");
        read(1880,pitot,held ? I2C_ERR_TIMEOUT : silent ? I2C_ERR_NACK : 0);
        read(2100,baro,held ? I2C_ERR_TIMEOUT : 0);
        read(12100,baro,held ? I2C_ERR_TIMEOUT : 0);
        read(13000,baro);
        require(port->fault(device[0],false,0),"Fault still active");
        read(13400,pitot);
        read(22100,pitot);
        read(31857,baro);
        read(32100,baro);
        require(!bus.devices.timer_count() && !receiving,"Incomplete final window");
        done = true;
        sc_pause();
    }
};
}

int sc_main(int argc,char** argv) try {
    require(argc==4,"pressure-bench MODEL PLUGIN clean|silent|stretch|held");
    const std::string_view mode = argv[3];
    require(mode=="clean" || mode=="silent" || mode=="stretch" || mode=="held","Unknown trial");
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
