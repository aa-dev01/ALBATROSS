#pragma once
#include <cstdint>

namespace albatross::pressure {

// Synthetic read-only I2C device. Pull low or release, never drive high.
// Each instance sees the same resolved lines and owns its own conversion.
class Sensor {
public:
    static constexpr unsigned pitot = 0x28, barometer = 0x76;
    explicit Sensor(unsigned address) : address_(address) {}

    bool publish(int code) {
        const bool differential = address_==pitot;
        if (differential ? code<-32768 || code>32767 : code<0 || code>0xfffff) return false;
        latest_ = differential ? static_cast<uint16_t>(code) : static_cast<unsigned>(code);
        valid_ = true;
        return true;
    }
    void reset() { *this = Sensor(address_); }
    void silence(bool silent) { silent_ = silent; }
    // A one-shot hold starts as the matching write address ACK ends.
    bool take_hold() {
        const bool result = hold_;
        hold_ = false;
        return result;
    }

    bool pins(bool scl,bool sda) {
        const bool rise = scl && !clock_, fall = !scl && clock_;
        const bool condition = scl && clock_ && sda!=data_;
        clock_ = scl;
        data_ = sda;
        if (condition) {
            state_ = sda ? State::idle : State::address;
            bits_ = shift_ = 0;
            low_ = false;
        } else if (rise) {
            switch (state_) {
            case State::address:
            case State::pointer:
                shift_ = (shift_<<1) | unsigned(sda);
                if (++bits_==8) {
                    const bool address = state_==State::address;
                    ack_ = address ? (!silent_ && (shift_>>1)==address_) : shift_==0;
                    next_ = !ack_ || !address ? State::idle :
                            (shift_&1) ? State::send : State::pointer;
                    state_ = State::offer;
                }
                break;
            case State::ack: state_ = State::accepted; break;
            case State::send:
                if (++bits_==8) state_ = State::release;
                break;
            case State::listen:
                next_ = sda ? State::idle : State::send;
                state_ = State::advance;
                break;
            default: break;
            }
        } else if (fall) {
            switch (state_) {
            case State::offer:
                low_ = ack_;
                state_ = State::ack;
                break;
            case State::accepted:
                bits_ = shift_ = 0;
                state_ = next_;
                low_ = false;
                if (state_==State::pointer) hold_ = true;
                if (state_==State::send) {
                    // Freeze the status and the entire word on read-address ACK.
                    snapshot_ = latest_;
                    ready_ = valid_;
                    index_ = 0;
                    low_ = zero();
                }
                break;
            case State::send: low_ = zero(); break;
            case State::release:
                low_ = false;
                state_ = State::listen;
                break;
            case State::advance:
                state_ = next_;
                bits_ = 0;
                if (index_<4) ++index_;
                low_ = state_==State::send && zero();
                break;
            default: break;
            }
        }
        return low_;
    }

private:
    bool zero() const {
        const unsigned width = address_==pitot ? 2 : 3;
        if (index_>width) return false; // No wrapping past the last byte.
        const unsigned byte = index_ ? snapshot_>>(8*(width-index_)) : unsigned(ready_);
        return !(byte & (0x80u>>bits_));
    }
    enum class State { idle,address,pointer,offer,ack,accepted,send,release,listen,advance };
    State state_{}, next_{};
    unsigned address_, latest_{}, snapshot_{}, bits_{}, shift_{}, index_{};
    bool clock_{true}, data_{true}, low_{}, ack_{}, valid_{}, ready_{}, silent_{}, hold_{};
};

}
