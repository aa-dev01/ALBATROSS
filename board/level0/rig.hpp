#pragma once
// Only for echo.vhd. Its stalled input read is a fixed point of the RTL.
// Do not use this clock optimization with the lab's running counters or a UAV.
// GCC cannot prove that the blocking SystemC FIFO read initialized its output.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#include "arm/platform.hpp"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
#include <dlfcn.h>
#include <memory>
#include <stdexcept>

namespace albatross {
using namespace sc_core;

class EchoRig final : public sc_module {
    struct Close { void operator()(void* handle) const { dlclose(handle); } };
    std::unique_ptr<void, Close> module_;
    const vzlab_arm_api* api_{};
    std::unique_ptr<void, void(*)(void*)> instance_{nullptr, nullptr};
    const bool continuous_;
    sc_signal<bool> clk_{"clk"}, irq_{"irq"};
    tlm2axilite_bridge<32,32> bridge_{"bridge", false};
    remoteport_tlm_memory_master gp0_{"gp0"};
    remoteport_tlm_wires interrupts_{"interrupts",1,0}, resets_{"resets",0,17};
    sc_vector<sc_signal<bool>> reset_n_{"reset_n",17};

    void clockDriver() {
        for (;;) {
            if (!continuous_ && stalled()) {
                // In this fixture, the only bus master is blocked on this
                // exact read. Even in continuous mode no state changes here.
                // Keep a future event queued beyond the 5 ms host frontier.
                // With only async activity, SystemC can otherwise wait for
                // input while the caller waits for sc_start() to finish.
                wait(10, SC_MS, switches.value_changed_event() | buttons.value_changed_event() |
                     reset_n_[0].value_changed_event() | pins.arvalid.value_changed_event());
                // Inputs are admitted AFTER settling their time frontier.
                wait(sc_time::from_value(10'000 - sc_time_stamp().value() % 10'000));
            }
            clk_ = true;
            wait(5, SC_NS);
            clk_ = false;
            wait(5, SC_NS);
        }
    }

    void evaluate() {
        vzlab_arm_pins in{
            pins.awaddr.read().to_uint(), pins.wdata.read().to_uint(), pins.wstrb.read().to_uint(),
            pins.araddr.read().to_uint(), switches.read().to_uint(), buttons.read().to_uint(),
            clk_.read(), reset_n_[0].read(), pins.awvalid.read(), pins.wvalid.read(),
            pins.bready.read(), pins.arvalid.read(), pins.rready.read()};
        char error[256]{};
        if (api_->eval(instance_.get(), sc_time_stamp().value(), &in, &values, error, sizeof error))
            throw std::runtime_error(error);
        pins.awready = values.awready;
        pins.wready = values.wready;
        pins.bvalid = values.bvalid;
        pins.bresp = values.bresp;
        pins.arready = values.arready;
        pins.rvalid = values.rvalid;
        pins.rdata = values.rdata;
        pins.rresp = values.rresp;
        irq_ = values.irq;
    }

public:
    sc_signal<bool> endpoint_reset{"endpoint_reset"};
    sc_signal<sc_bv<8>> switches{"switches"};
    sc_signal<sc_bv<5>> buttons{"buttons"};
    vzlab::arm::AxiSignals pins;
    vzlab::arm::Endpoint rp;
    vzlab::arm::Router router{"router"};
    vzlab_arm_values values{};

    bool stalled() const {
        return reset_n_[0].read() && pins.arvalid.read() && !pins.arready.read() &&
               !pins.rvalid.read() && !pins.awvalid.read() && !pins.wvalid.read() &&
               pins.awready.read() && pins.wready.read() && !pins.bvalid.read() &&
               pins.araddr.read().to_uint() == 0x28;
    }

    SC_HAS_PROCESS(EchoRig);
    EchoRig(sc_module_name name, int socket, const char* file, bool continuous)
        : sc_module(name), module_(dlopen(file, RTLD_NOW | RTLD_LOCAL)),
          continuous_(continuous), rp("remote_port", socket) {
        if (!module_) throw std::runtime_error(dlerror());
        const auto entry = reinterpret_cast<decltype(&vzlab_arm_model_entry_v1)>(
            dlsym(module_.get(), "vzlab_arm_model_entry_v1"));
        if (!entry || !(api_ = entry()) || api_->version != 1 || api_->bytes != sizeof(*api_) ||
            !api_->create || !api_->destroy || !api_->eval) throw std::runtime_error("Bad lab RTL ABI");
        instance_ = {api_->create(1,1), api_->destroy};
        if (!instance_) throw std::runtime_error("Cannot instantiate RTL");
        vzlab_arm_pins high{};
        high.reset_n = 1;
        char error[256]{};
        if (api_->eval(instance_.get(),0,&high,&values,error,sizeof error))
            throw std::runtime_error(error);

        rp.rst(endpoint_reset);
        rp.register_dev(7, &gp0_);
        rp.register_dev(9, &interrupts_);
        rp.register_dev(10, &resets_);
        for (size_t i=0; i<reset_n_.size(); ++i) resets_.wires_out[i](reset_n_[i]);
        interrupts_.wires_in[0](irq_);
        gp0_.sk.bind(router.target);
        router.initiator.bind(bridge_.tgt_socket);
        bridge_.clk(clk_);
        bridge_.resetn(reset_n_[0]);
        pins.bind(bridge_);

        SC_THREAD(clockDriver);
        SC_METHOD(evaluate);
        sensitive << clk_ << reset_n_[0] << switches << buttons << pins.awaddr << pins.awvalid
                  << pins.wvalid << pins.wdata << pins.wstrb << pins.bready << pins.arvalid
                  << pins.araddr << pins.rready;
    }
};
} // namespace albatross
