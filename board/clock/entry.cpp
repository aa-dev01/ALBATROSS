// Cold-start the lab's own ARM diagnostic on its continuous 100 MHz platform.
// No firmware substitutions, skipped edges or synthesized interrupt times.
#include "arm/platform.hpp"
#include "profile.hpp"
#include "cost.hpp"
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace sc_core;

// Scope: one in-order GP0 master and level-sensitive IRQs. There is no
// independent DMA master that could require another request during a fence.
class Clock final : public Iremoteport_tlm_sync {
    uint64_t request{};
    sc_time completion{};
    bool transfer{};
    const uint64_t horizon;
    std::ofstream trace;
    Gp0Profile profile;

    void align(int64_t ns, bool can_sync) {
        ALB_SCOPE(align);
        if (!can_sync || ns < 0 || uint64_t(ns) > UINT64_MAX / 1000)
            throw std::runtime_error("Invalid peer time or nested synchronization");
        request = uint64_t(ns);
        auto at = sc_time::from_value(request * 1000);
        if (at < sc_time_stamp())
            throw std::runtime_error("Request behind settled FPGA time at " + std::to_string(ns));
        if (at > sc_time_stamp()) sc_core::wait(at - sc_time_stamp());
    }

    // sc_pause returns to the kernel owner at the end of this delta.
    // The owner drains *all* same-time updates before letting the RP
    // thread send a response. A fixed number of wait(0) calls is unsafe.
    void fence() {
        ALB_SCOPE(fence);
        paused = true;
        sc_pause();
        sc_core::wait(release);
        paused = false;
    }

  public:
    bool paused{}, terminal{}, syncing{};
    bool on_bus() const { return transfer; }
    uint64_t waited(uint64_t ns) const {
        return wait_ns + (transfer && completion == SC_ZERO_TIME ? ns - request : 0);
    }
    sc_event release;
    uint64_t syncs{}, accesses{}, wait_ns{};

    Clock(const char* path, uint64_t stop) : horizon(stop) {
        if (!std::getenv("ALB_AXI_CLOCK")) throw std::runtime_error("Use the paired clock runner");
        trace.exceptions(std::ios::badbit | std::ios::failbit);
        trace.open(std::string(path) + ".clock");
    }
    void reset() override {}
    void sync() override {}
    void account_time(int64_t ns) override { align(ns, true); }
    int64_t map_time(sc_time time) override {
        if (time.value() % 1000) throw std::runtime_error("Fractional nanosecond on Remote-Port");
        return time.value() / 1000;
    }
    sc_time get_current_time() override { return sc_time_stamp(); }
    sc_time get_local_time() override { return completion; }
    void inc_local_time(sc_time) override { throw std::runtime_error("Unexpected TLM time advance"); }
    void pre_wire_cmd(int64_t ns, bool ok) override { align(ns, ok); }
    void post_wire_cmd(int64_t, bool) override { fence(); }
    void pre_sync_cmd(int64_t ns, bool ok) override {
        align(ns, ok);
        ++syncs;
        trace << "SYNC " << request << ' ' << sc_time_stamp().value() << '\n';
        if (request > horizon) throw std::runtime_error("Missed terminal synchronization");
        terminal = request == horizon;
        syncing = true;
        fence();
        syncing = false;
    }
    void pre_memory_master_cmd(int64_t ns, bool ok) override {
        ALB_PHASE(service);
        profile.enter();
        align(ns, ok);
        if (transfer) throw std::runtime_error("Overlapping GP0 requests");
        if (request >= horizon) throw std::runtime_error("Unbounded GP0 request");
        transfer = true;
        ++accesses;
    }
    // The pinned RP master calls this once after b_transport, then encodes
    // request timestamp + get_local_time() in its response. The AXI bridge
    // already consumed time in the kernel. Return elapsed time only for the
    // response. A wire timestamp always comes from get_current_time().
    void set_local_time(sc_time delta) override {
        if (!transfer || delta != SC_ZERO_TIME || completion != SC_ZERO_TIME)
            throw std::runtime_error("Unexpected annotated AXI delay");
        const auto now = uint64_t(map_time(sc_time_stamp()));
        if (now <= request || now - request > 1000 || now > horizon)
            throw std::runtime_error("Invalid GP0 service time");
        wait_ns += now - request;
        {
            ALB_SCOPE(trace);
            trace << "GP0 " << request << ' ' << sc_time_stamp().value() << '\n';
        }
        completion = sc_time::from_value((now - request) * 1000);
        fence();
    }
    void post_memory_master_cmd(int64_t, bool) override {
        transfer = false;
        completion = SC_ZERO_TIME;
        profile.leave();
        ALB_PHASE(dispatch);
    }
    uint64_t finish() {
        profile.report(std::cout);
        trace.close();
        return request;
    }
};

// Count the actual RTL handshakes separately from the transaction log.
// In particular W and AW may have fired before a pause even if B has not.
struct Pins : sc_module {
    vzlab::arm::AxiSignals& axi;
    uint64_t ar{}, r{}, aw{}, w{}, b{};
    SC_HAS_PROCESS(Pins);
    Pins(sc_module_name name, vzlab::arm::Platform& board) : sc_module(name), axi(board.pins) {
        SC_METHOD(sample);
        sensitive << board.fclk0.posedge_event();
        dont_initialize();
    }
    void sample() {
        ar += axi.arvalid && axi.arready;
        r += axi.rvalid && axi.rready;
        aw += axi.awvalid && axi.awready;
        w += axi.wvalid && axi.wready;
        b += axi.bvalid && axi.bready;
        ALB_EDGE(sc_time_stamp().value() / 1000);
    }
    std::string counts() const {
        return " ar=" + std::to_string(ar) + " r=" + std::to_string(r) + " aw=" + std::to_string(aw) +
               " w=" + std::to_string(w) + " b=" + std::to_string(b);
    }
};

// Only the kernel owner can read here. The RP thread is blocked in a
// transfer or holding its SYNC response and all same-time wires have run.
void confirm_peer(int fd, uint32_t id, uint64_t ns) {
    rp_pkt_sync query{}, expected{}, actual{};
    rp_encode_sync(id, 0, &query, ns);
    rp_encode_sync_resp(id, 0, &expected, ns);
    if (send(fd, &query, sizeof query, MSG_NOSIGNAL) != sizeof query)
        throw std::runtime_error("Cannot request window confirmation");
    pollfd peer{fd, POLLIN, 0};
    if (poll(&peer, 1, 5000) <= 0 || recv(fd, &actual, sizeof actual, MSG_WAITALL) != sizeof actual ||
        std::memcmp(&actual, &expected, sizeof actual))
        throw std::runtime_error("Missing or incorrect peer time at " + std::to_string(ns));
}

void hold_window(int fd, uint32_t id, uint64_t ns, const Clock& clock, const Pins& pins, uint64_t done) {
    ALB_SCOPE(world);
    confirm_peer(fd, id, ns);
    const std::string key = std::to_string(id) + " " + std::to_string(ns);
    const auto phase = clock.syncing ? "sync" : clock.paused ? "reply" : "transfer";
    const auto row = "WINDOW " + key + " " + phase + " issued=" + std::to_string(clock.accesses) +
                     " done=" + std::to_string(done) + " wait=" + std::to_string(clock.waited(ns)) +
                     pins.counts();
    std::cout << row << std::endl;
    if (send(STDIN_FILENO, row.data(), row.size(), MSG_NOSIGNAL) != ssize_t(row.size()))
        throw std::runtime_error("World channel lost");
    char command[96];
    const auto n = recv(STDIN_FILENO, command, sizeof command, MSG_TRUNC);
    if (n <= 0 || size_t(n) >= sizeof command || std::string_view(command, n) != "RESUME " + key)
        throw std::runtime_error("Missing or out-of-order world release");
}

void settle() {
    ALB_SCOPE(settle);
    while (sc_pending_activity_at_current_time())
        sc_start(SC_ZERO_TIME);
}

int connect_peer(const char* path) {
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (std::strlen(path) >= sizeof(addr.sun_path)) throw std::runtime_error("Invalid RP socket");
    std::strcpy(addr.sun_path, path);

    // The launcher sees the socket at bind(). QEMU may still be about to
    // listen(). A probe connection would consume its one Remote-Port peer.
    using namespace std::chrono;
    const auto deadline = steady_clock::now() + seconds(1);
    bool waiting = false;
    for (;;) {
        const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) throw std::runtime_error(std::strerror(errno));
        if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) return fd;
        const int error = errno;
        ::close(fd); // A failed connect leaves the socket state unspecified.
        if (error != ECONNREFUSED) throw std::runtime_error(std::strerror(error));
        if (steady_clock::now() >= deadline)
            throw std::runtime_error("Remote-Port startup timed out after connection refused");
        if (!waiting) std::cerr << "clock-entry: waiting for Remote-Port listener\n";
        waiting = true;
        std::this_thread::sleep_for(milliseconds(1));
    }
}

void ready(vzlab::arm::Endpoint& rp) {
    ALB_SCOPE(poll);
    pollfd peer{rp.socket, rp.poll_events(), 0};
    int result;
    do {
        result = poll(&peer, 1, 10000);
    } while (result < 0 && errno == EINTR);
    if (result <= 0 || (peer.revents & (POLLERR | POLLNVAL | POLLHUP)))
        throw std::runtime_error("Remote-Port disconnected or stalled");
    rp.ready.notify(SC_ZERO_TIME);
}

uint64_t number(const char* str) {
    uint64_t value{};
    auto end = str + std::strlen(str);
    auto [p, ec] = std::from_chars(str, end, value);
    if (ec != std::errc{} || p != end || !value || value > 1'000'000'000)
        throw std::runtime_error("Invalid stop time in ns");
    return value;
}
} // namespace

int sc_main(int argc, char** argv) try {
    if (argc != 4 && argc != 5) throw std::runtime_error("clock-entry MODEL SOCKET LOG [STOP_NS]");
    const uint64_t horizon = argc == 5 ? number(argv[4]) : 25'000;
    const auto param = std::getenv("ALB_WINDOW_NS");
    const auto period = param ? number(param) : 0;
    if (period && horizon % period) throw std::runtime_error("Incomplete last window");
    sc_set_time_resolution(1, SC_PS);
    tlm_utils::tlm_quantumkeeper::set_global_quantum(sc_time(1000, SC_NS));
    const int fd = connect_peer(argv[2]);
    Clock clock(argv[3], horizon);
    vzlab::arm::Platform board("platform", fd, argv[1], argv[3], 1, 1);
    std::unique_ptr<Pins> pins;
    if (period || std::getenv("ALB_COUNT_PINS")) pins = std::make_unique<Pins>("monitor", board);
    board.rp.sync = &clock;
    board.endpoint_reset = true;
    sc_start(SC_ZERO_TIME);
    settle();
    board.endpoint_reset = false;
    // The pinned lab retires an individual capture at 1 MiB. Rotate
    // the same stream on a settled boundary, before any row is lost.
    auto& bus = *board.router.log;
    bus.exceptions(std::ios::badbit | std::ios::failbit);
    uint64_t next_part = 12'000;
    uint64_t next = period;
    const timeval timeout{10, 0};
    if (period && (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) ||
                   setsockopt(STDIN_FILENO, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout)))
        throw std::runtime_error("Cannot configure window sockets");
    const auto start = std::chrono::steady_clock::now();
    ALB_START();
    for (;;) {
        const auto limit =
            period && next < horizon ? sc_time::from_value(next * 1000) - sc_time_stamp() : sc_time(1, SC_MS);
        sc_start(limit);
        settle();
        if (period && sc_time_stamp().value() == next * 1000 &&
            (clock.syncing || (next < horizon && clock.on_bus()))) {
            hold_window(fd, next / period, next, clock, *pins, board.router.transactions);
            next += period;
        }
        if (board.rp.waiting)
            ready(board.rp);
        else if (clock.paused) {
            if (clock.terminal) break;
            if (board.router.transactions == next_part) {
                ALB_SCOPE(trace);
                bus.close();
                bus.open(std::string(argv[3]) + "." + std::to_string(next_part));
                next_part += 12'000;
            }
            clock.release.notify(SC_ZERO_TIME);
        }
        if (sc_time_stamp().value() > (horizon + 1'000'000) * 1000)
            throw std::runtime_error("No terminal synchronization");
    }
    ALB_FINISH(std::cout);
    auto elapsed =
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start);
    bus.flush();
    const auto peer_ns = clock.finish();
    if (board.router.transactions != clock.accesses || board.router.trace_dropped)
        throw std::runtime_error("Incomplete bus evidence");
    if (period && next != horizon + period) throw std::runtime_error("Missing world release");
    if (pins) std::cout << "PINS" << pins->counts() << std::endl;
    std::cout << "STOP peer_ns=" << peer_ns << " systemc_ps=" << sc_time_stamp().value()
              << " transactions=" << clock.accesses << " wait_ns=" << clock.wait_ns
              << " syncs=" << clock.syncs << " wall_ns=" << elapsed.count() << std::endl;
    return 0;
} catch (const std::exception& e) {
    std::cerr << "clock-entry: " << e.what() << '\n';
    return 1;
}
