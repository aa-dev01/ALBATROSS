#pragma once

#include <memory>
#include <string_view>

namespace albatross {

// Surrogate for bench flights. Bump the scenario suffix if starting conditions change.
inline constexpr std::string_view model_id = "JSBSim-1.3.3-66f7fafc/J3Cub/EDDI-airborne-v1";
inline constexpr double spawn_throttle = 0.65;

// Normalized manual inputs. Positive means nose up, right wing down, nose right.
// Axes are in [-1, 1], throttle in [0, 1]. No feedback or trim is applied.
struct Controls {
    double pitch{}, roll{}, yaw{}, throttle{};
};

// Velocity of the air mass, pointing toward its direction of travel.
struct Wind {
    double north_mps{}, east_mps{}, down_mps{};
};

// Signed force and its positive direction in body forward/right/down axes.
struct Force { double newtons{}, forward{}, right{}, down{}; };
struct Aerodynamics { Force lift, drag, side; };
// Model outputs recomputed on replay for the ground instrument bench.
struct InstrumentSource {
    double forward{}, right{}, down{}; // CG specific force, m/s²
    double totalPa{}, staticPa{};
};

// World-private ground truth. Never serialize this into the aircraft link.
struct Truth {
    double latitude_deg, longitude_deg; // Geodetic latitude, east-positive longitude.
    double altitude_m, agl_m;           // Model altitude ASL, clearance above ground.
    double roll_rad, pitch_rad, heading_rad;
    double airspeed_mps;                // True airspeed.
    double north_mps, east_mps, down_mps;
    double p_rad_s, q_rad_s, r_rad_s;   // Body angular rates relative to Earth.
};

// One owner on the world thread. Reconstruct for reset rather than reusing JSBSim state.
class Dynamics {
public:
    enum class Model { pistonCub, electricCub, tern };
    explicit Dynamics(double dt_s, bool electric = false);
    Dynamics(double dt_s, Model model);
    double rpm() const;
    double thrustN() const;
    double propulsionRollNm() const;
    double motorWatts() const;
    // Last propeller evaluation, using the pre-integration shaft speed.
    double densityKgM3() const;
    double advanceRatio() const;
    double propellerLoadWatts() const;
    Aerodynamics aerodynamics() const;
    InstrumentSource instruments() const;
    ~Dynamics();
    [[nodiscard]] Truth truth() const;
    void setGround(double metres);
    double spanMetres() const;
    Truth step(Controls input, Wind wind = {}, double airRoll = 0);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace albatross
