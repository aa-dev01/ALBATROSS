# Manual flight dynamics

The host calls `Dynamics::step` once for each authorized world tick. The engine
has no wall clock, background worker, flight controller, or board connection.
Only the world owns `Truth`. An aircraft must receive measurements through
a separate instrument model. The types below describe the **host bench** and
carry no commitment about the eventual aircraft wiring.

## Model and starting state

The bench loads JSBSim v1.3.3 and generates two local variants of the pinned
[J3Cub model](https://github.com/JSBSim-Team/jsbsim/blob/66f7fafc07fe13e7ede9db20873030fed2881713/aircraft/J3Cub/J3Cub.xml).
This educational surrogate is a full-size, 65 hp piston aircraft with fuel,
a propeller and conventional controls. Its model author describes the
coefficients as a mixture of public data and estimates. It gives us an
established six-degree-of-freedom flight model for developing world tools.
It cannot validate the mass, handling, electric propulsion, battery endurance,
or damage behavior of Abdullah's future UAV.

The airborne scenario begins over a flat approximation of Tempelhof at
52.473° N, 13.402° E. Ground elevation is nominally 50 m. The aircraft starts
300 m above that surface, heading west at 36 m/s true airspeed and 2° angle
of attack. The engine is already running. A manual starting throttle of 65%
is available as `spawn_throttle`. The plane is deliberately untrimmed. It will
pitch and roll with centered controls. There is no stabilization or target state.

The [Tempest experiment](../docs/tempest.md) uses a separate build-tree
copy of the same model with JSBSim's electric engine rated at 48 kW.
Its propeller starts at 2,100 RPM. The world computes the available shaft
power before each step and converts it to a normalized motor input.
After the step, it checks the engine output and records the propeller's
RPM and thrust. Existing mass properties and propeller tables remain
surrogate assumptions. The original piston model stays available.

## Host contract

Use one world thread and one `Dynamics` instance per flight. Construct a fresh
instance for replay. Construction configures JSBSim's process-wide debug level.
Nonzero `JSBSIM_DEBUG` or `JSBSIM_DISPERSE` environment overrides are refused.
Read the initial state with `truth()`. Each `step(controls, wind, airRoll)` applies
the supplied inputs, runs one integration step and returns the resulting
state. Use the integer tick as the time reference. Even fixed-step floating
point additions in the engine can accumulate rounding error.

| Input | Range or unit | Positive meaning |
| --- | --- | --- |
| `Controls.pitch` | −1 to 1 | Nose up |
| `Controls.roll` | −1 to 1 | Right wing down |
| `Controls.yaw` | −1 to 1 | Nose right |
| `Controls.throttle` | 0 to 1 | Higher throttle |
| `Wind.north_mps`, `east_mps`, `down_mps` | m/s | Air moves toward north, east, down respectively |
| `airRoll` | rad/s, defaults to zero | Local air rotates right wing down |

Both generated aircraft use `p-aero - atmosphere/span-roll-rad_sec` in
the side-force and roll-damping terms that refer to aerodynamic roll rate.
The [nine-station model](../docs/ocean.md) estimates this correction. The
body-rate term in yaw is unchanged. The configured build checks for exactly
two references in the upstream model. The downloaded source remains intact.

These are manual or recorded inputs. The wrapper validates their ranges
and converts the elevator and rudder signs for this model. Its
[control mapping](https://github.com/JSBSim-Team/jsbsim/blob/66f7fafc07fe13e7ede9db20873030fed2881713/aircraft/J3Cub/Systems/Conventional%20Controls.xml)
adds zero trim, clips and scales deflections. No autopilot is loaded.
The upstream surfaces use direct scaling. Explicit actuator lag, rate limits
and failures belong before this interface.

The engine receives uniform wind at the aircraft each tick. The internal
turbulence mode is explicitly disabled. JSBSim subtracts the transformed
air velocity from body velocity in `FGAuxiliary::Run` and uses the resulting
airspeed to compute aerodynamic forces. A single uniform vector cannot
represent an asymmetric one-wing gust. Such a model requires spatially
resolved loading and independent validation.

| World output | Definition |
| --- | --- |
| `latitude_deg`, `longitude_deg` | Geodetic latitude and east-positive longitude in degrees |
| `altitude_m`, `agl_m` | JSBSim radial altitude above its sea-level ellipsoid and distance above terrain in meters. These definitions can differ by millimeters even on fixed terrain. |
| `roll_rad`, `pitch_rad`, `heading_rad` | Local Euler angles in radians. Heading clockwise from true north. |
| `airspeed_mps` | True airspeed in m/s before instrument effects |
| `north_mps`, `east_mps`, `down_mps` | Earth-relative velocity resolved in local NED axes in m/s |
| `p_rad_s`, `q_rad_s`, `r_rad_s` | Body angular rates relative to Earth in rad/s, resolved along forward, right, down axes |

The wrapper rejects invalid inputs before stepping. If the engine stops or
produces a non-finite result, discard that instance. Ground contact and
experiment termination policy belong to the host.

## Source build

From the repository root with CMake 3.28+, Ninja, and C/C++ compilers:

```sh
cmake -S . -B build/native -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/native --target albatross_dynamics -j4
```

CMake fetches [the pinned upstream revision](https://github.com/JSBSim-Team/jsbsim/tree/66f7fafc07fe13e7ede9db20873030fed2881713)
and checks the tarball digest in `dynamics/CMakeLists.txt`. For offline
configuration, bring that same archive as `.deps/jsbsim/source.tar.gz`.
The development executable reads its model XML from the absolute path to
the extracted upstream source in the build tree. Keep that tree intact.
A distributable package will need the model files, a relocatable data path,
and the [upstream license](https://github.com/JSBSim-Team/jsbsim/blob/66f7fafc07fe13e7ede9db20873030fed2881713/COPYING).

Replay comparisons should preserve the binary, model data, initial conditions,
step size, tick-ordered manual inputs and wind. The `model_id` string records
the upstream version and scenario revision. It cannot detect edits made to
an extracted XML file. Cross-compiler and cross-CPU bit identity remain open.
