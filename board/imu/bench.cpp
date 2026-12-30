// SystemC test equipment only. The lab's unmodified VHDL clocks the SPI pins.
// The fixed AXI stimulus never makes a flight decision or runs on a guest.
#include "port.hpp"
#include "sensor.hpp"
#include "spi/engine.hpp"
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <stdexcept>
#include <string_view>

namespace {
using namespace albatross::imu;
using namespace sc_core;

void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}

struct Bench : sc_module {
    // The full reference keeps SystemC's periodic clock. Only the isolated
    // streaming experiment can park it while the fixed stimulus is idle.
    std::unique_ptr<sc_clock> full;
    sc_signal<bool> gated{"gated"};
    sc_signal_in_if<bool>& clk;
    unsigned windows;
    std::ostringstream events;
    void record(const char* event,unsigned value) {
        auto& sink = windows ? static_cast<std::ostream&>(events) : std::cout;
        sink << sc_time_stamp().value() << ',' << event << ',' << value << (windows ? ';' : '\n');
    }
    sc_signal<bool> reset_n{"reset_n"}, drdy{"drdy"};
    vzlab::spi::Engine spi;
    tlm_utils::simple_initiator_socket<Bench> stimulus{"stimulus"};
    sc_event conversion;
    const Port* port;
    void* device;
    unsigned start_ns;
    bool done{};
    unsigned rx_edges{}, samples{};
    bool receiving{};

    SC_HAS_PROCESS(Bench);
    Bench(sc_module_name name,const char* model,const char* plugin,unsigned start,
          unsigned count=0,bool park=false)
        : sc_module(name),
          full(park ? nullptr : std::make_unique<sc_clock>("clk",sc_time(10,SC_NS))),
          clk(park ? static_cast<sc_signal_in_if<bool>&>(gated) : *full),
          windows(count),spi("spi",model,plugin),start_ns(start) {
        spi.clk(clk);
        spi.reset_n(reset_n);
        stimulus.bind(spi.bridge.tgt_socket);
        port = static_cast<const Port*>(spi.devices.library(0).extension(port_id));
        device = spi.devices.instance(0);
        require(port && device,"IMU conversion port missing");
        if (park) { SC_THREAD(parked_clock); }
        SC_THREAD(run);
        SC_THREAD(ready_line);
        SC_METHOD(observe_ready);
        sensitive << drdy;
        SC_METHOD(observe_pins);
        sensitive << spi.sclk.changed_event() << spi.cs.changed_event();
        dont_initialize();
        SC_METHOD(observe_axi);
        sensitive << clk.posedge_event();
        dont_initialize();
    }
    void check_idle() const {
        const auto& p = spi.pins;
        require(reset_n.read() && !receiving && !p.awvalid.read() && !p.wvalid.read() &&
                !p.bvalid.read() && !p.arvalid.read() && !p.rvalid.read() &&
                !(spi.values.status & (SPI_BUSY|SPI_SELECTED)) && spi.cs.binary() &&
                !spi.sclk.binary() && spi.miso.read().z && spi.devices.idle() &&
                spi.devices.timer_count()==0 && !drdy.read(),"SPI did not settle");
    }
    void parked_clock() {
        // Fixed test fixture only. One read starts 1 us into each 5 ms slot.
        // Leave 8 us active. The next edge stays on the 100 MHz grid.
        for (;;) {
            for (unsigned i=0;i<800;++i) {
                gated = true;
                wait(5,SC_NS);
                gated = false;
                wait(5,SC_NS);
            }
            check_idle();
            wait(4992,SC_US);
        }
    }
    void publish(const Axes& axes) {
        require(spi.devices.idle() && port->publish(device,axes.data()),"Rejected conversion");
        conversion.notify(SC_ZERO_TIME);
    }
    void ready_line() {
        // The stock engine's five-net graph has no interrupt pin. Mirror the
        // device level on a separate wire after the plugin's committed delta.
        for (;;) {
            wait(conversion | spi.cs.changed_event() | spi.reset.changed_event());
            wait(SC_ZERO_TIME);
            drdy.write(port->ready(device));
        }
    }
    void observe_ready() { record("drdy",drdy.read()); }
    void observe_pins() {
        if (!reset_n.read()) return;
        if (spi.cs.binary()) {
            record("select",0);
        } else if (spi.sclk.binary()) {
            ++samples;
            record("sample",2*spi.mosi.binary()+spi.miso.binary());
        } else if (spi.cs.changed_event().triggered()) {
            record("select",1);
        }
    }
    void observe_axi() {
        const auto& p = spi.pins;
        if (p.arvalid.read() && p.arready.read()) {
            receiving = p.araddr.read().to_uint()==SPI_RX;
            if (receiving) record("rx_request",SPI_RX);
        }
        if (receiving && p.rvalid.read() && p.rready.read()) {
            require(!p.rresp.read().to_uint(),"AXI error response");
            ++rx_edges;
            record("rx_response",p.rdata.read().to_uint());
            receiving = false;
        }
    }
    std::uint32_t access(tlm::tlm_command op,unsigned reg,std::uint32_t word=0) {
        tlm::tlm_generic_payload tx;
        tx.set_command(op);
        tx.set_address(reg);
        tx.set_data_ptr(reinterpret_cast<unsigned char*>(&word));
        tx.set_data_length(sizeof(word));
        tx.set_streaming_width(sizeof(word));
        sc_time delay = SC_ZERO_TIME;
        stimulus->b_transport(tx,delay);
        require(tx.is_response_ok() && delay==SC_ZERO_TIME,"Unexpected AXI completion");
        return word;
    }
    void burst() {
        access(tlm::TLM_WRITE_COMMAND,SPI_COMMAND,SPI_SELECT);
        for (unsigned i=0;i<13;++i) {
            access(tlm::TLM_WRITE_COMMAND,SPI_TX,i ? 0 : Sensor::read);
            access(tlm::TLM_WRITE_COMMAND,SPI_COMMAND,SPI_START);
            unsigned status;
            do {
                status = access(tlm::TLM_READ_COMMAND,SPI_STATUS);
            } while (status & SPI_BUSY);
            require(status==(SPI_SELECTED|SPI_DONE),"Byte failed");
            const auto response = access(tlm::TLM_READ_COMMAND,SPI_RX);
            record("returned",response);
        }
        access(tlm::TLM_WRITE_COMMAND,SPI_COMMAND,SPI_DESELECT);
        wait(30,SC_NS);
        require(spi.miso.read().z==1,"MISO remained driven after deselect");
        record("ready_after",drdy.read());
    }
    void run() {
        wait(40,SC_NS);
        reset_n = true;
        wait(1,SC_US);
        require(!drdy.read() && spi.miso.read().z==1,"Invalid power-up state");
        if (windows) {
            for (unsigned i=1;i<=windows;++i) {
                wait(sc_time(i*5000+1,SC_US)-sc_time_stamp());
                burst();
                require(samples==104*i && rx_edges==13*i && !drdy.read(),"Bad window");
            }
            done = true;
            return;
        }
        wait(sc_time(start_ns,SC_NS)-sc_time_stamp());
        burst();
        wait(sc_time(5020,SC_US)-sc_time_stamp());
        burst();
        require(rx_edges==26 && samples==208 && !drdy.read(),"Incomplete pair");
        done = true;
        sc_pause();
    }
};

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
