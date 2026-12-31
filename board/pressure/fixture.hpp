#pragma once
// Fixed host stimulus. Independent plugin instances share the stock
// controller's resolved I2C lines. The guest and aircraft PL are absent.
#include "port.hpp"
#include "sensor.hpp"
#include "i2c/engine.hpp"
#include <array>
#include <memory>
#include <vector>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace albatross::pressure::fixture {
using namespace sc_core;
using namespace albatross::pressure;
inline void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
inline void log_event(const char* key,uint64_t value) {
    std::cout << sc_time_stamp().value() << ',' << key << ',' << value << '\n';
}

struct Bench : sc_module {
    std::unique_ptr<sc_clock> full;
    sc_signal<bool> gated{"gated"};
    sc_signal_in_if<bool>& clk;
    bool integrated;
    sc_signal<bool> reset_n{"reset_n"};
    vzlab::i2c::Engine bus;
    tlm_utils::simple_initiator_socket<Bench> host{"host"};
    const Port* port{};
    std::array<void*,4> device{};
    std::string_view mode;
    bool shared{};
    struct Conversion { unsigned us,slot; int64_t code{}; };
    std::vector<Conversion> tape;
    static constexpr unsigned addresses[]{Sensor::pitot,Sensor::barometer,Sensor::compass,Sensor::battery};
    static constexpr const char* names[]{"pitot","static","compass","battery"};
    bool done{}, receiving{};
    unsigned received{};

    SC_HAS_PROCESS(Bench);
    Bench(sc_module_name name,const char* model,const char* plugin,std::string_view trial,bool combined=false)
        : sc_module(name),
          full(combined ? nullptr : std::make_unique<sc_clock>("clk",sc_time(10,SC_NS))),
          clk(combined ? static_cast<sc_signal_in_if<bool>&>(gated) : *full),
          integrated(combined),bus("i2c",model,plugin),mode(trial) {
        bus.clk(clk);
        bus.reset_n(reset_n);
        host.bind(bus.bridge.tgt_socket);
        // The lab graph is ordered SCL, RESET_n, SDA. Its default device is the pitot.
        constexpr auto rights = VZLAB_READ|VZLAB_SUBSCRIBE|VZLAB_DRIVE;
        shared = mode.starts_with("shared-");
        if (shared) mode.remove_prefix(7);
        require(mode=="clean" || mode=="silent" || mode=="stretch" || mode=="held" ||
                (integrated && shared && mode=="boundary"),"Unknown trial");
        const char* configs[]{"","barometer","compass","battery"};
        device[0] = bus.devices.instance(0);
        for (unsigned i=1;i<(shared ? 4u : 2u);++i) {
            const auto id = bus.devices.add(plugin,configs[i],{
                {"reset_n",vzlab::NetId::reset_n,VZLAB_READ|VZLAB_SUBSCRIBE},
                {"scl",static_cast<vzlab::NetId>(0),rights,VZLAB_OPEN_DRAIN},
                {"sda",static_cast<vzlab::NetId>(2),rights,VZLAB_OPEN_DRAIN}});
            require(id==i,"Device slot mismatch");
            device[i] = bus.devices.instance(id);
        }
        port = static_cast<const Port*>(bus.devices.library(0).extension(port_id));
        require(port,"Device port missing");
        if (integrated) {
            require(shared,"Integrated bench needs four devices");
            SC_THREAD(parked_clock);
        } else {
            load();
            SC_THREAD(conversions);
        }
        SC_THREAD(run);
        SC_METHOD(lines);
        sensitive << bus.scl.changed_event() << bus.sda.changed_event();
        dont_initialize();
        SC_METHOD(axi);
        sensitive << clk.posedge_event();
        dont_initialize();
    }
    void load() {
        if (shared) tape = {{900,0},{900,1},{900,2},{900,3},{2000,0},{12000,1},{12000,2},{12000,3}};
        else tape = {{500,0},{500,1},{2000,0},{12000,1},{22000,0},{32000,1}};
        std::string line,expected;
        require(bool(std::getline(std::cin,line)) && std::cin.peek()==EOF,"Expected one conversion tape");
        std::istringstream input(line);
        for (unsigned i=0;i<tape.size();++i) {
            auto& code = tape[i].code;
            require(bool(input>>code),"Missing conversion");
            require(Sensor::accepts(addresses[tape[i].slot],code),"Invalid code");
            if (i) expected += ' ';
            expected += std::to_string(code);
        }
        require(line==expected,"Malformed conversion tape");
    }
    void parked_clock() {
        // Only fixed stimulus can park. Keep the clock running through all
        // transfers, including the complete hold and recovery experiment.
        for (auto [start,end] : {std::pair{0u,950u},std::pair{1998900u,2012100u}}) {
            if (start) at(start);
            for (auto i=start;i<end;++i) {
                for (int j=0;j<100;++j) {
                    gated = true;
                    wait(5,SC_NS);
                    gated = false;
                    wait(5,SC_NS);
                }
            }
            const auto& p = bus.pins;
            require(!receiving && !p.awvalid.read() && !p.wvalid.read() && !p.bvalid.read() &&
                    !p.arvalid.read() && !p.rvalid.read() && bus.devices.idle() &&
                    !bus.devices.timer_count() && bus.scl.binary() && bus.sda.binary(),
                    "Cannot park an active bus");
        }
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
        // Local zero is flight time 1.998 s. Publish simultaneous conversions
        // in one evaluation before the next fabric edge.
        unsigned last = 0;
        for (auto [us,slot,code] : tape) {
            if (us!=last) at(us);
            last = us;
            require(bus.devices.idle() && port->publish(device[slot],code),"Invalid conversion");
            log_event(names[slot],slot ? code : uint16_t(code));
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
        const unsigned n = 1+Sensor::width(address);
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
        at(us+(integrated && us>=1000 ? 1998000 : 0));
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
        if (shared) {
            read(420,Sensor::compass);
            read(680,Sensor::battery);
            read(1000,Sensor::compass);
            read(1300,Sensor::battery);
        } else {
            read(560,baro);
            read(800,pitot);
        }
        const bool held = mode=="held", silent = mode=="silent";
        // The combined fixture arms the hold at 1,999,905,130 ns.
        // The boundary case expires exactly when grant 400 ends.
        const bool boundary = mode=="boundary";
        const uint64_t delay_ns = boundary ? 94870 : held ? 10700000 : mode=="stretch" ? 15000 : 0;
        require(port->fault(device[0],silent,delay_ns*1000),"Could not arm fault");
        read(1880,pitot,(held || boundary) ? I2C_ERR_TIMEOUT : silent ? I2C_ERR_NACK : 0);
        const auto blocked = held ? I2C_ERR_TIMEOUT : 0;
        read(2100,baro,blocked);
        if (shared) {
            read(2300,Sensor::compass,blocked);
            read(2600,Sensor::battery,blocked);
            read(11830,Sensor::compass,blocked);
        }
        read(12100,baro,blocked);
        if (shared) read(12300,Sensor::battery,blocked);
        read(13000,baro);
        require(port->fault(device[0],false,0),"Fault still active");
        if (shared) {
            read(13200,Sensor::compass);
            read(13500,Sensor::battery);
            read(13750,pitot);
        } else {
            read(13400,pitot);
            read(22100,pitot);
            read(31857,baro);
            read(32100,baro);
        }
        require(!bus.devices.timer_count() && !receiving,"Incomplete final window");
        done = true;
        if (!integrated) sc_pause();
    }
};
}
