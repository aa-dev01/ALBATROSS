#include <albatross/dynamics.hpp>

#include <FGFDMExec.h>
#include <initialization/FGInitialCondition.h>
#include <models/FGAuxiliary.h>
#include <models/FGAccelerations.h>
#include <models/FGAtmosphere.h>
#include <models/FGAerodynamics.h>
#include <models/FGAircraft.h>
#include <models/FGFCS.h>
#include <models/FGPropagate.h>
#include <models/FGPropulsion.h>
#include <models/propulsion/FGEngine.h>
#include <models/propulsion/FGThruster.h>
#include <models/atmosphere/FGWinds.h>

#include <cmath>
#include <cstdlib>
#include <stdexcept>

namespace albatross {
namespace {
constexpr double m_per_ft = 0.3048;

bool enabled(const char* key) {
    const char* value = std::getenv(key);
    return value && std::strtol(value, nullptr, 0) != 0;
}
} // namespace

struct Dynamics::Impl {
    JSBSim::FGFDMExec fdm;
};

Dynamics::Dynamics(double dt_s, bool electric)
    : Dynamics(dt_s, electric ? Model::electricCub : Model::pistonCub) {}

Dynamics::Dynamics(double dt_s, Model model) {
    const bool tern = model == Model::tern;
    const bool electric = model != Model::pistonCub;
    if (!std::isfinite(dt_s) || dt_s <= 0.0) {
        throw std::invalid_argument("Expected a finite positive JSBSim integration step");
    }

    // JSBSim reads both switches before the constructor returns. Refuse external
    // model dispersion and console output rather than changing the process environment.
    if (enabled("JSBSIM_DEBUG") || enabled("JSBSIM_DISPERSE")) {
        throw std::runtime_error("Unset JSBSIM_DEBUG and JSBSIM_DISPERSE for ALBATROSS");
    }
    JSBSim::FGJSBBase::debug_lvl = 0;
    impl_ = std::make_unique<Impl>();
    auto& fdm = impl_->fdm;
    fdm.SetRootDir(SGPath(ALBATROSS_FDM_ROOT));
    fdm.SetAircraftPath(SGPath(ALBATROSS_AIRCRAFT_ROOT));
    fdm.SetPropertyValue("atmosphere/span-roll-rad_sec",0.);
    fdm.SetEnginePath(SGPath("engine"));
    fdm.SetSystemsPath(SGPath("systems"));
    fdm.Setdt(dt_s);
    if (!fdm.LoadModel(tern ? "Tern" : electric ? "ElectricCub" : "J3Cub")) {
        throw std::runtime_error("Failed to load JSBSim model from " ALBATROSS_FDM_ROOT);
    }
    fdm.DisableInput();
    fdm.DisableOutput();
    fdm.GetWinds()->SetTurbType(JSBSim::FGWinds::ttNone);

    // Airborne manual bench over Tempelhof, flat ground. No aircraft trim solver.
    auto ic = fdm.GetIC();
    ic->SetGeodLatitudeDegIC(52.473);
    ic->SetLongitudeDegIC(13.402);
    ic->SetTerrainElevationFtIC(50.0 / m_per_ft);
    ic->SetAltitudeAGLFtIC(300.0 / m_per_ft);
    ic->SetPsiDegIC(270.0);
    ic->SetVtrueFpsIC((tern ? 18.0 : 36.0) / m_per_ft);
    ic->SetAlphaDegIC(2.0);
    if (!fdm.RunIC()) {
        throw std::runtime_error("JSBSim failed to initialize the airborne scenario");
    }
    if (electric) {
        auto motor = fdm.GetPropulsion()->GetEngine(0);
        if (motor->GetType() != JSBSim::FGEngine::etElectric)
            throw std::runtime_error("Expected JSBSim electric engine");
        motor->GetThruster()->SetRPM(tern ? 5200 : 2100);
    } else fdm.GetPropulsion()->SetEngineRunning(0);
    fdm.GetFCS()->SetThrottleCmd(0, tern ? 0.3 : spawn_throttle);
}

Dynamics::~Dynamics() = default;

double Dynamics::rpm() const {
    return impl_->fdm.GetPropulsion()->GetEngine(0)->GetThruster()->GetRPM();
}
double Dynamics::thrustN() const {
    return impl_->fdm.GetPropulsion()->GetEngine(0)->GetThrust() * 4.4482216152605;
}
double Dynamics::propulsionRollNm() const {
    return impl_->fdm.GetPropulsion()->GetMoments(1) * (4.4482216152605 * m_per_ft);
}
double Dynamics::motorWatts() const {
    return impl_->fdm.GetPropulsion()->GetEngine(0)->GetPowerAvailable() * (745.7 / 550.);
}

double Dynamics::densityKgM3() const {
    // slugs/ft³ to kg/m³, with one slug equal to one lbf s²/ft
    return impl_->fdm.GetAtmosphere()->GetDensity()*4.4482216152605/std::pow(m_per_ft,4);
}
double Dynamics::advanceRatio() const {
    return impl_->fdm.GetPropertyValue("propulsion/engine/advance-ratio");
}
double Dynamics::propellerLoadWatts() const {
    return impl_->fdm.GetPropertyValue("propulsion/engine/propeller-power-ftlbps") * (745.7 / 550.);
}

Aerodynamics Dynamics::aerodynamics() const {
    const auto& aero = *impl_->fdm.GetAerodynamics();
    const auto& transform = impl_->fdm.GetAuxiliary()->GetTw2b();
    // JSBSim reports positive drag aft and positive lift up in wind axes.
    auto axis = [&](int i, double sign) {
        return Force{aero.GetvFw(i)*4.4482216152605, sign*transform(1,i),
                     sign*transform(2,i), sign*transform(3,i)};
    };
    return {axis(3,-1), axis(1,-1), axis(2,1)};
}

InstrumentSource Dynamics::instruments() const {
    const auto& fdm = impl_->fdm;
    const auto& a = fdm.GetAccelerations()->GetBodyAccel();
    constexpr double pascal = 4.4482216152605 / (m_per_ft*m_per_ft);
    return {a(1)*m_per_ft,a(2)*m_per_ft,a(3)*m_per_ft,
            fdm.GetAuxiliary()->GetTotalPressure()*pascal,fdm.GetAtmosphere()->GetPressure()*pascal};
}

void Dynamics::setGround(double metres) {
    if (!std::isfinite(metres)) throw std::invalid_argument("Non-finite terrain elevation");
    impl_->fdm.GetPropagate()->SetTerrainElevation(metres / m_per_ft);
}

double Dynamics::spanMetres() const {
    return impl_->fdm.GetAircraft()->GetWingSpan()*m_per_ft;
}

Truth Dynamics::step(Controls input, Wind wind, double airRoll) {
    if (!std::isfinite(airRoll)) throw std::invalid_argument("Invalid air roll rate");
    const auto axis_ok = [](double x) { return x >= -1.0 && x <= 1.0; };
    if (!axis_ok(input.pitch) || !axis_ok(input.roll) || !axis_ok(input.yaw) ||
        !(input.throttle >= 0.0 && input.throttle <= 1.0)) {
        throw std::invalid_argument("Manual control outside normalized range");
    }
    if (!std::isfinite(wind.north_mps) || !std::isfinite(wind.east_mps) ||
        !std::isfinite(wind.down_mps)) {
        throw std::invalid_argument("Non-finite wind velocity");
    }

    auto& fdm = impl_->fdm;
    auto controls = fdm.GetFCS();
    // In this model, positive elevator and rudder deflection induce negative
    // pitch and yaw moments respectively. Expose pilot-positive axes instead.
    controls->SetDeCmd(-input.pitch);
    controls->SetDaCmd(input.roll);
    controls->SetDrCmd(-input.yaw);
    controls->SetThrottleCmd(0, input.throttle);
    fdm.SetPropertyValue("atmosphere/span-roll-rad_sec",airRoll);
    fdm.GetWinds()->SetWindNED(wind.north_mps / m_per_ft, wind.east_mps / m_per_ft,
                               wind.down_mps / m_per_ft);
    if (!fdm.Run()) {
        throw std::runtime_error("JSBSim stopped during integration");
    }
    return truth();
}

Truth Dynamics::truth() const {
    const auto& fdm = impl_->fdm;
    const auto p = fdm.GetPropagate();
    // JSBSim vectors are 1-based. Euler = roll/pitch/heading, velocity = N/E/D.
    const Truth t{
        p->GetGeodLatitudeDeg(), p->GetLongitudeDeg(),
        p->GetAltitudeASLmeters(), p->GetDistanceAGL() * m_per_ft,
        p->GetEuler(1), p->GetEuler(2), p->GetEuler(3),
        fdm.GetAuxiliary()->GetVtrueFPS() * m_per_ft,
        p->GetVel(1) * m_per_ft, p->GetVel(2) * m_per_ft, p->GetVel(3) * m_per_ft,
        p->GetPQR(1), p->GetPQR(2), p->GetPQR(3)
    };
    for (double x : {t.latitude_deg, t.longitude_deg, t.altitude_m, t.agl_m,
                     t.roll_rad, t.pitch_rad, t.heading_rad, t.airspeed_mps,
                     t.north_mps, t.east_mps, t.down_mps, t.p_rad_s, t.q_rad_s, t.r_rad_s}) {
        if (!std::isfinite(x)) {
            throw std::runtime_error("JSBSim produced non-finite world state");
        }
    }
    return t;
}

} // namespace albatross
