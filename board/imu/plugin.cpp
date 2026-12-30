#include "port.hpp"
#include "sensor.hpp"
#include <vzlab/plugin_v1.h>
#include <algorithm>
#include <cstring>
#include <new>

namespace {
using namespace albatross::imu;
struct Device {
    const vzlab_host_v1* host;
    vzlab_pin pins[4]{};
    vzlab_driver miso{};
    Sensor sensor{};
    bool enabled{};
    vzlab_status drive(std::optional<bool> bit) const {
        const vzlab_logic64 value{bit.value_or(false),0,!bit.has_value(),1,0};
        return host->drive(host->context,miso,&value);
    }
};

vzlab_status create(const vzlab_host_v1* h,const vzlab_instance_v1* d,void** out) {
    if (!out || !h || !d || h->header.abi_major!=1 || d->header.abi_major!=1 ||
        h->header.struct_bytes<VZLAB_HOST_REQUIRED_BYTES || d->header.struct_bytes<sizeof(*d))
        return VZLAB_E_ABI;
    *out = new(std::nothrow) Device{h};
    return *out ? VZLAB_OK : VZLAB_E_CAPACITY;
}

vzlab_status connect(void* instance) {
    auto& d = *static_cast<Device*>(instance);
    unsigned i = 0;
    for (auto name : {"reset_n","cs_n","sclk","mosi"}) {
        const auto rc = d.host->resolve(d.host->context,name,1,VZLAB_READ|VZLAB_SUBSCRIBE,&d.pins[i++]);
        if (rc) return rc;
    }
    return d.host->bind(d.host->context,"miso",1,VZLAB_PUSH_PULL,&d.miso);
}

vzlab_status reset(void* instance) {
    auto& d = *static_cast<Device*>(instance);
    d.enabled = false;
    d.sensor.reset();
    return d.drive({});
}

vzlab_status dispatch(void* instance,const vzlab_batch_v1* batch) {
    auto& d = *static_cast<Device*>(instance);
    if (!batch || batch->header.abi_major!=1 || batch->header.struct_bytes<sizeof(*batch) ||
        batch->header.flags || batch->count>4096 || batch->stride<sizeof(vzlab_event) ||
        batch->stride%8 || (batch->count && (!batch->events || reinterpret_cast<uintptr_t>(batch->events)%8)))
        return VZLAB_E_ABI;
    for (unsigned i=0; i<batch->count; ++i) {
        const auto* ptr = static_cast<const unsigned char*>(batch->events)+i*size_t(batch->stride);
        const auto& e = *reinterpret_cast<const vzlab_event*>(ptr);
        if (e.kind!=VZLAB_EVENT_PIN || e.flags ||
            std::find(d.pins,d.pins+4,e.target)==d.pins+4) return VZLAB_E_ARGUMENT;
    }
    bool in[4]{};
    for (unsigned i=0; i<4; ++i) {
        vzlab_logic64 v{};
        if (auto rc = d.host->read(d.host->context,d.pins[i],&v)) return rc;
        if (v.x_mask || v.z_mask || v.width!=1) return VZLAB_E_PLUGIN;
        in[i] = v.bits;
    }
    d.enabled = in[0];
    return d.drive(d.sensor.pins(in[0],in[1],in[2],in[3]));
}

bool publish(void* instance,const std::int16_t* six) {
    auto& d = *static_cast<Device*>(instance);
    if (!d.enabled || !six) return false;
    Axes sample;
    std::copy_n(six,sample.size(),sample.begin());
    d.sensor.publish(sample);
    return true;
}
bool ready(const void* instance) { return static_cast<const Device*>(instance)->sensor.ready(); }
const void* extension(const char* name) {
    static const Port port{publish,ready};
    return name && std::strcmp(name,port_id)==0 ? &port : nullptr;
}
vzlab_status stop(void* instance) {
    static_cast<Device*>(instance)->enabled = false;
    return VZLAB_OK;
}
void destroy(void* instance) { delete static_cast<Device*>(instance); }
}

extern "C" VZLAB_EXPORT const vzlab_plugin_v1* vzlab_plugin_entry_v1() {
    static const vzlab_plugin_v1 api{VZLAB_HEADER(vzlab_plugin_v1),"albatross.tern.imu/1",
        create,connect,reset,reset,dispatch,stop,destroy,extension};
    return &api;
}
