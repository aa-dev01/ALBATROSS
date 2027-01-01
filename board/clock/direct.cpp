// In-process driver for the pinned, single-master lab_axil diagnostic only.
// QEMU holds the BQL during every callback. One boot, one model, one owner.
#include "direct.h"
#include "profile.hpp"
#include "cost.hpp"
#include "arm/model_abi.h"
#include <chrono>
#include <charconv>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <fstream>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

namespace {
using Timer = std::chrono::steady_clock;
using std::to_string;

[[noreturn]] void fail(const char* why) {
    std::fprintf(stderr, "ALBATROSS direct: %s\n", why);
    std::exit(EXIT_FAILURE);
}

// Keep the full reference text, but format each high-frequency row once.
// Each insertion checks remaining capacity before writing into the buffer.
class Row {
    char bytes[160];
    char* cursor = bytes;
  public:
    Row& add(std::string_view text) {
        if (text.size() > size_t(bytes+sizeof bytes-cursor)) fail("Trace row too long");
        std::memcpy(cursor, text.data(), text.size());
        cursor += text.size();
        return *this;
    }
    Row& number(uint64_t value, int base = 10) {
        auto [end, error] = std::to_chars(cursor, bytes+sizeof bytes, value, base);
        if (error != std::errc{}) fail("Trace number too long");
        cursor = end;
        return *this;
    }
    void write(std::ofstream& stream) {
        add("\n");
        stream.write(bytes, cursor-bytes);
    }
};

struct Driver {
    AlbHost host;
    const vzlab_arm_api* api{};
    void* model{};
    vzlab_arm_pins in{};
    vzlab_arm_values out{};
#ifdef ALB_BUFFER_TRACE
    // Storage must outlive the filebufs, including across bus segment rotation.
    char bus_buffer[256 * 1024], clock_buffer[256 * 1024];
#endif
    std::ofstream bus, clock, log;
    std::string path;
    Timer::time_point begin;
    uint64_t now{}, next{}, syncs{}, issued{}, done{}, wait{}, ar{}, r{}, aw{}, w{}, b{};
    bool irq{};
    const bool all_edges = std::getenv("ALB_ALL_EDGES") != nullptr;
    Gp0Profile profile;

    void eval() {
        char error[256]{};
        ALB_SCOPE(model);
        if (api->eval(model, now * 1000, &in, &out, error, sizeof error)) fail(error);
    }

    explicit Driver(AlbHost config) : host(config), next(host.period) {
        auto dir = std::getenv("ALB_LOG_DIR");
        auto lib = std::getenv("ALB_MODEL");
        if (!dir || !lib) fail("Missing model or log directory");
        path = std::string(dir) + "/bus.log";
        for (auto f : {&bus, &log, &clock}) f->exceptions(std::ios::badbit | std::ios::failbit);
#ifdef ALB_BUFFER_TRACE
        bus.rdbuf()->pubsetbuf(bus_buffer, sizeof bus_buffer);
        clock.rdbuf()->pubsetbuf(clock_buffer, sizeof clock_buffer);
#endif
        bus.open(path);
        clock.open(path + ".clock");
        log.open(std::string(dir) + "/worker.log");
        auto handle = dlopen(lib, RTLD_LOCAL | RTLD_NOW);
        if (!handle) fail(dlerror());
        auto entry = reinterpret_cast<decltype(&vzlab_arm_model_entry_v1)>(
            dlsym(handle, "vzlab_arm_model_entry_v1"));
        if (!entry || !(api = entry()) || api->version != 1 || api->bytes != sizeof(*api) ||
            !(model = api->create(1, 1))) fail("Invalid diagnostic model");
        in.reset_n = 1;
        eval();
        in.reset_n = 0;
        in.clk = 1;
        eval();
        if (out.irq || out.ticks) fail("Model did not reset");
        bus << "RESET ps=0 reset_n=0 source=QEMU_SLCR_wire0\nIRQ ps=0 level=0 rtl_ticks=0\n";
        begin = Timer::now();
        ALB_START();
    }

    std::string pins() const {
        return " ar=" + to_string(ar) + " r=" + to_string(r) + " aw=" + to_string(aw) +
               " w=" + to_string(w) + " b=" + to_string(b);
    }

    void hold(const char* phase, uint64_t partial = 0) {
        if (!next || now < next) return;
        ALB_SCOPE(world);
        if (now != next) fail("Missed boundary");
        const auto id = next / host.period;
#ifdef ALB_BUFFER_TRACE
        bus.flush();
        clock.flush();
#endif
        host.window(host.port, id, now);
        auto key = to_string(id) + " " + to_string(now);
        auto row = "WINDOW " + key + " " + phase + " issued=" + to_string(issued) +
                   " done=" + to_string(done) + " wait=" + to_string(wait + partial) + pins();
        log << row << std::endl;
        if (send(STDIN_FILENO, row.data(), row.size(), MSG_NOSIGNAL) != ssize_t(row.size()))
            fail("World channel lost");
        char buf[96];
        auto n = recv(STDIN_FILENO, buf, sizeof buf, MSG_TRUNC);
        if (n <= 0 || size_t(n) >= sizeof buf || std::string_view(buf, n) != "RESUME " + key)
            fail("Wrong world release");
        next += host.period;
    }

    void wire() {
        if (irq == out.irq) return;
        irq = out.irq;
        bus << "IRQ ps=" << now * 1000 << " level=" << irq << " rtl_ticks=" << out.ticks << '\n';
        host.irq(host.port, now, irq);
    }

    // The pinned fixture asynchronously resets every register. While held
    // low without a master, only clock phase can change. Restore it before
    // release. Once released, evaluate both transitions even during WFI.
    void advance(uint64_t until) {
        ALB_SCOPE(align);
        if (until < now || until > host.stop || (next && until > next)) fail("Clock overrun");
        if (!in.reset_n && !all_edges) {
            now = until;
            const bool high = now % 10 < 5;
            if (in.clk != high) {
                in.clk = high;
                eval();
            }
            return;
        }
        while ((now / 5 + 1) * 5 <= until) {
            now = (now / 5 + 1) * 5;
            in.clk ^= 1;
            eval();
            if (in.clk) ALB_EDGE(now);
            wire();
        }
        now = until;
    }

    void reset(uint64_t ns, unsigned dev, unsigned line, unsigned level) {
        if (dev != 10 || line >= 17 || level > 1) fail("Unknown fabric wire");
        if (line || level == in.reset_n) return;
        advance(ns);
        if (!level) fail("Reassertion outside diagnostic scope");
        in.reset_n = level;
        eval();
        bus << "RESET ps=" << now * 1000 << " reset_n=1 source=QEMU_SLCR_wire0\n";
        wire();
    }

    uint64_t access(uint64_t start, uint64_t addr, unsigned size, bool write, uint64_t& data) {
        ALB_SCOPE(service);
        profile.enter();
        advance(start);
        const unsigned lane = addr & 3;
        if (!in.reset_n || start >= host.stop || addr < 0x43c00000 || addr >= 0x43c01000 ||
            (size != 1 && size != 2 && size != 4) || lane + size > 4)
            fail("Unsupported GP0 transfer");
        const unsigned shift = 8 * lane;
        const uint64_t mask = (uint64_t{1} << (8 * size)) - 1;
        ++issued;
        if (write) {
            in.awaddr = addr & ~3u;
            in.wstrb = ((1u << size) - 1) << lane;
            in.wdata = (data & mask) << shift;
            in.awvalid = in.wvalid = in.bready = 1;
        } else {
            in.araddr = addr & ~3u;
            in.arvalid = in.rready = 1;
        }
        eval();
        for (;;) {
            hold("transfer", now - start);
            auto tick = (now / 5 + 1) * 5;
            if (next && next < tick) {
                now = next;
                continue;
            }
            if (tick > host.stop || tick - start > 1000) fail("No AXI completion");
            now = tick;
            const auto prior = out;
            in.clk ^= 1;
            eval();
            if (in.clk) {
                // Both sides sample the pre-edge values. Never infer a
                // handshake from a fixed latency or a post-edge READY.
                if (in.awvalid && prior.awready) { ++aw; in.awvalid = 0; }
                if (in.wvalid && prior.wready) { ++w; in.wvalid = 0; }
                if (in.arvalid && prior.arready) { ++ar; in.arvalid = 0; }
                if (in.rready && prior.rvalid) {
                    if (prior.rresp || in.arvalid) fail("Invalid R response");
                    ++r;
                    data = (prior.rdata >> shift) & mask;
                    in.rready = 0;
                }
                if (in.bready && prior.bvalid) {
                    if (prior.bresp || in.awvalid || in.wvalid) fail("Invalid B response");
                    ++b;
                    in.bready = 0;
                }
                ALB_EDGE(now);
                eval();
                if (!in.rready && !in.bready) break;
            }
            wire();
        }
        wait += now - start;
        {
            ALB_SCOPE(trace);
            Row{}.add("GP0 ").number(start).add(" ").number(now * 1000).write(clock);
            Row{}.add("BUS ps=").number(now * 1000).add(" n=").number(++done)
                 .add(write ? " op=W addr=" : " op=R addr=").number(addr, 16)
                 .add(" data=").number(data & mask, 16).add(" size=").number(size)
                 .add(" status=1").write(bus);
        }
        wire();
        if (now < host.stop) hold("reply");
        if (done % 12000 == 0 && now < host.stop) {
            ALB_SCOPE(trace);
            bus.close();
            bus.open(path + "." + to_string(done));
        }
        profile.leave();
        return now;
    }

    void sync(uint64_t ns) {
        advance(ns);
        ++syncs;
        Row{}.add("SYNC ").number(now).add(" ").number(now * 1000).write(clock);
        hold("sync");
        if (ns != host.stop) return;
        if (issued != done || ar != r || aw != b || w != b || r + b != done ||
            (next && next != host.stop + host.period)) fail("Incomplete run");
        clock.close();
        bus.close();
        ALB_FINISH(log);
        profile.report(log);
        log << "PINS" << pins() << '\n';
        auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Timer::now() - begin);
        log << "STOP peer_ns=" << ns << " rtl_ps=" << now * 1000 << " transactions=" << done
            << " wait_ns=" << wait << " syncs=" << syncs << " wall_ns=" << elapsed.count() << '\n';
        log.close();
        api->destroy(model);
    }
};
Driver* driver;
} // namespace

extern "C" const AlbEngine* alb_open(AlbHost host) {
    if (driver) fail("Only one fabric is supported");
    static Driver instance(host);
    driver = &instance;
    static const AlbEngine engine{
        [](uint64_t ns) { driver->sync(ns); },
        [](uint64_t ns, unsigned dev, unsigned line, unsigned level) { driver->reset(ns, dev, line, level); },
        [](uint64_t ns, uint64_t addr, unsigned size, unsigned write, uint64_t* data) {
            return driver->access(ns, addr, size, write, *data);
        }};
    return &engine;
}
