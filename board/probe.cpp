// SystemC front end for the lab's stock fixture and the Level 0 echo.
// All input admission and observation happens on the one kernel owner thread.
#include "level0/rig.hpp"
#include <type_traits>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstring>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace sc_core;
using Clock = std::chrono::steady_clock;
using vzlab::arm::Platform;

class Remote {
public:
    explicit Remote(const char* path) {
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        if (std::strlen(path) >= sizeof(address.sun_path))
            throw std::runtime_error("Remote-Port socket path too long");
        std::strcpy(address.sun_path, path);
        fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) throw std::runtime_error("Remote-Port socket creation failed");
        if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address))) {
            const std::string error = std::strerror(errno);
            close(fd);
            throw std::runtime_error("Remote-Port connection failed: " + error);
        }
    }
    Remote(const Remote&) = delete;
    Remote& operator=(const Remote&) = delete;
    ~Remote() { close(fd); }
    int fd;
};

// One outstanding transaction in the stock lab_axil model. Each new read
// response or write response asserts valid exactly once, even under backpressure.
// GPIO is registered on the same rising FCLK edge as a new write response.
template<class Board>
struct Monitor final : sc_module {
    SC_HAS_PROCESS(Monitor);
    explicit Monitor(sc_module_name name, Board& p) : sc_module(name), board(p) {
        SC_METHOD(read_response);
        sensitive << board.pins.rvalid.posedge_event();
        dont_initialize();
        SC_METHOD(write_response);
        sensitive << board.pins.bvalid.posedge_event();
        dont_initialize();
    }
    void read_response() {
        if (board.pins.rresp.read().to_uint()) throw std::runtime_error("AXI read error");
        ++reads;
        if (!sample_ps) {
            const unsigned data = board.pins.rdata.read().to_uint();
            const unsigned word = board.switches.read().to_uint() | (board.buttons.read().to_uint() << 8);
            if (data == word) {
                sample_ps = sc_time_stamp().value();
                sample = data;
            }
        }
    }
    void write_response() {
        if (board.pins.bresp.read().to_uint()) throw std::runtime_error("AXI write error");
        ++writes;
        const unsigned gpio = board.values.gpio;
        if (gpio != last) {
            changes.emplace_back(sc_time_stamp().value(), gpio);
            last = gpio;
            if (stop_on_change) sc_pause();
        }
    }
    Board& board;
    uint64_t reads{}, writes{};
    unsigned last{}, sample{};
    std::optional<uint64_t> sample_ps;
    bool stop_on_change{};
    std::vector<std::pair<uint64_t, unsigned>> changes;
};

void settle() {
    while (sc_pending_activity_at_current_time()) sc_start(SC_ZERO_TIME);
}

template<class Board>
void advance(Board& p, Monitor<Board>& monitor, uint64_t end_ps) {
    // A nonblocking Remote-Port operation may pause the kernel early. Only
    // observed SystemC time, never requested duration, counts as progress.
    const auto target = sc_time::from_value(end_ps);
    settle();
    while (sc_time_stamp() < target && !(monitor.stop_on_change && !monitor.changes.empty())) {
        if (p.rp.waiting) {
            pollfd peer{p.rp.socket, p.rp.poll_events(), 0};
            int n;
            do { n = poll(&peer, 1, 10000); } while (n < 0 && errno == EINTR);
            if (n <= 0 || (peer.revents & (POLLERR | POLLHUP | POLLNVAL)))
                throw std::runtime_error("Remote-Port wait timed out or peer lost");
            p.rp.ready.notify(SC_ZERO_TIME);
        }
        sc_start(target - sc_time_stamp());
        settle();
    }
}

uint64_t number(std::istream& line, uint64_t maximum) {
    std::string token;
    uint64_t value{};
    if (!(line >> token)) throw std::runtime_error("missing command argument");
    const auto end = token.data() + token.size();
    const auto parsed = std::from_chars(token.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end || value > maximum)
        throw std::runtime_error("invalid argument: " + token);
    return value;
}

template<class Board>
void observe(Board& board, Monitor<Board>& monitor, const std::string& op,
             uint64_t end_ps, unsigned sw, unsigned buttons) {
    const auto start_ps = sc_time_stamp().value();
    if (end_ps <= start_ps) throw std::runtime_error("target must be in the future");
    monitor.stop_on_change = op == "send";
    monitor.changes.clear();
    monitor.sample_ps.reset();
    const auto start = Clock::now();
    board.switches.write(sw);
    board.buttons.write(buttons);
    advance(board, monitor, end_ps);
    const auto wall = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start);
    if constexpr (std::is_same_v<Board, albatross::EchoRig>) {
        if (!board.stalled()) throw std::runtime_error("Echo failed to reach the next blocked ARM read");
    } else if (op == "ready" && (!board.release_observed || !monitor.reads || !monitor.writes))
        throw std::runtime_error("no active switch/LED firmware at startup horizon");

    std::cout << "{\"op\":\"" << op << "\",\"start_ps\":" << start_ps
              << ",\"time_ps\":" << sc_time_stamp().value()
              << ",\"switches\":" << board.switches.read().to_uint()
              << ",\"buttons\":" << board.buttons.read().to_uint()
              << ",\"gpio\":" << (board.values.gpio)
              << ",\"transactions\":" << board.router.transactions
              << ",\"reads\":" << monitor.reads << ",\"writes\":" << monitor.writes
              << ",\"wall_ns\":" << wall.count() << ",\"change_ps\":";
    if (monitor.changes.empty()) std::cout << "null";
    else std::cout << monitor.changes.front().first;
    if (monitor.sample_ps)
        std::cout << ",\"sample_ps\":" << *monitor.sample_ps << ",\"sample\":" << monitor.sample;
    else std::cout << ",\"sample_ps\":null,\"sample\":null";
    std::cout << ",\"changes\":[";
    bool first = true;
    for (const auto& [ps, value] : monitor.changes) {
        if (!first) std::cout << ',';
        std::cout << '[' << ps << ',' << value << ']';
        first = false;
    }
    std::cout << "]}" << std::endl;
}
template<class Board>
int serve(Board& board) {
    Monitor monitor("monitor", board);
    board.endpoint_reset = true;
    sc_core::sc_start(1, sc_core::SC_PS);
    board.endpoint_reset = false;
    observe(board, monitor, "ready", 50'000'000, 0, 0);
    std::string text;
    while (std::getline(std::cin, text)) {
        std::istringstream line(text);
        std::string op, extra;
        if (!(line >> op)) continue;
        unsigned sw = board.switches.read().to_uint();
        unsigned buttons = board.buttons.read().to_uint();
        if (op == "tick" || op == "send") {
            sw = number(line, 255);
            buttons = number(line, 31);
        } else if (op != "until") {
            throw std::runtime_error("expected send SW BTN, tick SW BTN END_PS or until END_PS");
        }
        const auto end = op == "send" ? sc_core::sc_time_stamp().value() + 100'000'000
                                      : number(line, UINT64_MAX);
        if (line >> extra) throw std::runtime_error("unexpected argument: " + extra);
        observe(board, monitor, op, end, sw, buttons);
    }
    return 0;
}

} // namespace

int sc_main(int argc, char** argv) {
    try {
        if (argc < 3 || argc > 4) throw std::runtime_error("use board/probe.py to launch");
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
        tlm_utils::tlm_quantumkeeper::set_global_quantum(sc_core::sc_time(1000, sc_core::SC_NS));
        Remote peer(argv[1]);
        if (argc == 4) {
            const std::string mode(argv[3]);
            if (mode != "echo" && mode != "continuous") throw std::runtime_error("Invalid board mode");
            albatross::EchoRig board("echo",peer.fd,argv[2],mode == "continuous");
            return serve(board);
        }
        Platform board("board", peer.fd, argv[2]);
        return serve(board);
    } catch (const std::exception& e) {
        std::cerr << "albatross-board: " << e.what() << '\n';
        return 1;
    }
}
