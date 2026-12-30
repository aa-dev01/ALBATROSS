#pragma once
#include <cstdint>

// Owner-thread host extension, outside the SPI pin protocol. No host services
// or SystemC calls cross this boundary. Only complete six-code conversions.
namespace albatross::imu {
inline constexpr char port_id[] = "albatross.imu.conversion/1";
struct Port {
    bool (*publish)(void*, const std::int16_t* six);
    bool (*ready)(const void*);
};
}
