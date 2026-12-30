#include "port.hpp"
#include "sensor.hpp"
#include <vzlab/plugin_v1.h>
#include <algorithm>
#include <cstring>
#include <new>

namespace {
using namespace albatross::pressure;
struct Device {
    const vzlab_host_v1* host;
    Sensor sensor;
    vzlab_pin pins[3]{};
    vzlab_driver scl{},sda{};
    uint64_t delay{};
    bool enabled{},holding{};

    vzlab_status drive(vzlab_driver line,bool low) const {
        const vzlab_logic64 value{0,0,!low,1,0};
        return host->drive(host->context,line,&value);
    }
};

vzlab_status create(const vzlab_host_v1* h,const vzlab_instance_v1* d,void** out) {
    if (!out || !h || !d || h->header.abi_major!=1 || d->header.abi_major!=1 ||
        h->header.struct_bytes<VZLAB_HOST_REQUIRED_BYTES || d->header.struct_bytes<sizeof(*d) ||
        !d->configuration) return VZLAB_E_ABI;
    unsigned address = Sensor::pitot;
    if (!std::strcmp(d->configuration,"barometer")) address = Sensor::barometer;
    else if (!std::strcmp(d->configuration,"compass")) address = Sensor::compass;
    else if (!std::strcmp(d->configuration,"battery")) address = Sensor::battery;
    else if (*d->configuration) return VZLAB_E_ARGUMENT;
    *out = new(std::nothrow) Device{h,Sensor(address)};
    return *out ? VZLAB_OK : VZLAB_E_CAPACITY;
}

vzlab_status connect(void* instance) {
    auto& d = *static_cast<Device*>(instance);
    unsigned i = 0;
    for (auto name : {"reset_n","scl","sda"}) {
        const auto rc = d.host->resolve(d.host->context,name,1,VZLAB_READ|VZLAB_SUBSCRIBE,&d.pins[i++]);
        if (rc) return rc;
    }
    if (auto rc = d.host->bind(d.host->context,"scl",1,VZLAB_OPEN_DRAIN,&d.scl)) return rc;
    return d.host->bind(d.host->context,"sda",1,VZLAB_OPEN_DRAIN,&d.sda);
}

vzlab_status reset(void* instance) {
    auto& d = *static_cast<Device*>(instance);
    if (d.holding) {
        if (auto rc = d.host->timer_cancel(d.host->context,1)) return rc;
    }
    d.enabled = d.holding = false;
    d.delay = 0;
    d.sensor.reset();
    if (auto rc = d.drive(d.scl,false)) return rc;
    return d.drive(d.sda,false);
}

vzlab_status dispatch(void* instance,const vzlab_batch_v1* batch) {
    auto& d = *static_cast<Device*>(instance);
    if (!batch || batch->header.abi_major!=1 || batch->header.struct_bytes<sizeof(*batch) ||
        batch->header.flags || batch->count>4096 || batch->stride<sizeof(vzlab_event) ||
        batch->stride%8 || (batch->count && (!batch->events || reinterpret_cast<uintptr_t>(batch->events)%8)))
        return VZLAB_E_ABI;
    for (unsigned i=0;i<batch->count;++i) {
        const auto* ptr = static_cast<const unsigned char*>(batch->events)+i*size_t(batch->stride);
        const auto& e = *reinterpret_cast<const vzlab_event*>(ptr);
        if (e.flags) return VZLAB_E_ARGUMENT;
        if (e.kind==VZLAB_EVENT_TIMER && d.holding && e.cookie==1) {
            d.holding = false;
            if (auto rc = d.drive(d.scl,false)) return rc;
        } else if (e.kind!=VZLAB_EVENT_PIN ||
                   std::find(d.pins,d.pins+3,e.target)==d.pins+3) return VZLAB_E_ARGUMENT;
    }
    bool in[3]{};
    for (unsigned i=0;i<3;++i) {
        vzlab_logic64 v{};
        if (auto rc = d.host->read(d.host->context,d.pins[i],&v)) return rc;
        if (v.x_mask || v.z_mask || v.width!=1) return VZLAB_E_PLUGIN;
        in[i] = v.bits;
    }
    if (!in[0]) return reset(instance);
    d.enabled = true;
    const bool low = d.sensor.pins(in[1],in[2]);
    if (d.sensor.take_hold() && d.delay) {
        if (auto rc = d.drive(d.scl,true)) return rc;
        if (auto rc = d.host->timer_set(d.host->context,1,d.delay)) return rc;
        d.holding = true;
        d.delay = 0;
    }
    return d.drive(d.sda,low);
}

bool publish(void* instance,int64_t code) {
    auto& d = *static_cast<Device*>(instance);
    return d.enabled && d.sensor.publish(code);
}
bool fault(void* instance,bool silent,uint64_t hold_ps) {
    auto& d = *static_cast<Device*>(instance);
    if (!d.enabled || d.holding || (silent && hold_ps)) return false;
    d.sensor.silence(silent);
    d.delay = hold_ps;
    return true;
}
const void* extension(const char* name) {
    static const Port port{publish,fault};
    return name && std::strcmp(name,port_id)==0 ? &port : nullptr;
}
vzlab_status stop(void* instance) {
    static_cast<Device*>(instance)->enabled = false;
    return VZLAB_OK;
}
void destroy(void* instance) { delete static_cast<Device*>(instance); }
}

extern "C" VZLAB_EXPORT const vzlab_plugin_v1* vzlab_plugin_entry_v1() {
    static const vzlab_plugin_v1 api{VZLAB_HEADER(vzlab_plugin_v1),"albatross.tern.pressure/1",
        create,connect,reset,reset,dispatch,stop,destroy,extension};
    return &api;
}
