#pragma once
#include <array>
#include <cstdint>
#include <optional>

namespace albatross::imu {

// Synthetic mode-0 device. The world supplies only quantized conversions.
// No pilot, timestamp, sequence number or ground truth belongs on these pins.
using Axes = std::array<std::int16_t,6>;
class Sensor {
public:
    static constexpr unsigned read = 0x80;
    static constexpr unsigned valid = 1, unread = 2, overlap = 4;
    static constexpr unsigned frame_bits = 104;

    void reset() { *this = Sensor{}; }
    void publish(const Axes& axes) {
        latest_ = axes;
        if (status_ & unread) status_ |= overlap;
        status_ |= valid | unread;
        if (active_) changed_ = true;
    }
    bool ready() const { return (status_ & unread) != 0; }

    // One settled input snapshot per change. Nullopt means high impedance.
    std::optional<bool> pins(bool reset_n, bool cs_n, bool sclk, bool mosi) {
        if (!reset_n) {
            reset();
            return {};
        }
        if (cs_n) {
            // A short, malformed or overlong transaction consumes nothing.
            if (active_ && good_ && !changed_ && bits_ == frame_bits && !clock_ && !sclk)
                status_ &= valid;
            active_ = false;
            return {};
        }
        if (!active_) {
            active_ = true;
            changed_ = false;
            clock_ = sclk;
            good_ = !sclk;
            bits_ = command_ = 0;
            snapshot_ = latest_;
            flags_ = status_;
            out_ = next_bit();
        } else if (sclk != clock_) {
            clock_ = sclk;
            if (clock_) {
                if (bits_ < 8) command_ = (command_ << 1) | unsigned(mosi);
                if (bits_ == 7 && command_ != read) good_ = false;
                if (bits_ < frame_bits) ++bits_;
                else good_ = false;
            } else {
                out_ = next_bit();
            }
        }
        return out_;
    }

private:
    bool next_bit() const {
        if (!good_ || bits_ >= frame_bits) return false;
        if (bits_ < 8) return (flags_ >> (7-bits_)) & 1;
        const auto n = bits_ - 8;
        return (static_cast<std::uint16_t>(snapshot_[n/16]) >> (15-n%16)) & 1;
    }
    Axes latest_{}, snapshot_{};
    unsigned status_{}, flags_{}, bits_{}, command_{};
    bool active_{}, changed_{}, good_{}, clock_{}, out_{};
};

} // namespace albatross::imu
