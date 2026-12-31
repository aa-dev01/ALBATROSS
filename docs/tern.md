# Tern A1 · First Breath design review

![Tern A1 with an offset pitot, high wing, tail boom and fixed tricycle gear](evidence/Tern-A1.jpg)

**Cut the power. Watch the propeller.** Open [the flight study](evidence/tern.html) locally with both JPEGs beside it. Choose **Motor cut** and **0 W · 1.24 s**. At tick 248 the shaft input has reached zero. The propeller still turns at **5,196 rpm** and the model reports **6.16 N** of forward thrust. Select **Propeller load** at that same tick. The propeller absorbs 179 W from the slowing rotor. A spinning propeller alone cannot tell you whether the motor is powered.

**Select Table limit · 1.860 s**, focus the time slider and press the left arrow once. Advance ratio drops from 0.58686 to 0.58646. That one step crosses the edge of the available data. The shaded region marks where the motor-cut result depends on the table boundary.

This is an original electric UAV concept for ALBATROSS. It runs in a separate JSBSim bench. The [native deck](tern-deck.md) now supports both Tern and the Cub. The [later audit](flight-audit.md) found an unresolved propulsion discrepancy at the very first step. No board, automatic trim or feedback controller participates.

## What we drew

I chose a high wing and a conventional tail so the pitch, roll and yaw experiments each have a visible mechanical counterpart. The pod leaves space for a movable pack close to the wing. A narrow boom carries the tail. The pitot projects ahead of the left wing, outside the propeller disc. Its local flow still needs checking.

| Design estimate | Value |
|---|---|
| Length and pod diameter | 1.56 m and 0.18 m |
| Wing | 2.40 m span, 0.34 m root and 0.20 m tip, 3° dihedral and 2° incidence |
| Planform | 0.648 m², aspect ratio 8.89, mean aerodynamic chord 0.276 m |
| Horizontal tail and fin | 0.144 and 0.0672 m², quarter-chord arms 0.81 and 0.80 m |
| Mass and wing loading | 4.80 kg and 7.41 kg/m² |
| Centre of gravity | 0.531 m aft of the spinner tip, 0.011 m above its axis, 21.8% of mean aerodynamic chord |
| Roll, pitch and yaw inertia | 0.654, 0.484 and 1.060 kg m². Product of inertia Ixz = 0.0406 kg m² |
| Power | 900 W electric model, two-blade 18 × 8 inch propeller, 6S 8 Ah pack at 22.2 V nominal |

![Tern A1 from above, nose pointing up](evidence/Tern-plan.jpg)

[Design inputs](../dynamics/tern/design.json) drive the [geometry calculations](../dynamics/tern/geometry.py) and [Blender scene](../dynamics/tern/studio.py). Each mass row gives a part, mass in kg, centre aft and up in metres, then length, width and height in metres. Nine laterally centred uniform boxes and the parallel-axis theorem give the inertia estimate. The static mesh illustrates the layout. It supplies no aerodynamic data. The 320 g avionics allowance still needs a packaging and power budget.

## Five ten-second experiments

Start pointed west over Tempelhof, 300 m above flat ground, 18 m/s true airspeed, 2° angle of attack, 5,200 rpm and 30% throttle. No wind. Each run integrates 2,000 steps of 5 ms. The viewer and CSV files retain every tick. The viewer rounds the plotted values.

- **Neutral** keeps all surfaces centred. At ten seconds height is 300.31 m, bank is 13.79° left and heading is about 239°. Looking at height alone would miss a turn of more than 30°.
- **Motor cut** follows the same first second and then ramps to zero over 48 ticks. At ten seconds the aircraft is at 269.25 m, about 31 m below the powered case.
- **Pitch**, **Roll** and **Yaw** each request 12% of one axis for 0.20 s after the first second, then release it. Positive means nose up, right wing down and nose right respectively. Compare each body rate with neutral at tick 240. The bench limits travel to 3 normalized units/s in pitch and roll, 2.5 in yaw. Full travel corresponds to 20° elevator, opposing 18° ailerons and 25° rudder.

These are untrimmed model responses. They establish repeatability and control direction. They tell us little about straight-and-level performance in a real airframe.

## Where the estimates can fail

The [generator](../dynamics/tern/generate.py) builds a temporary copy of the pinned JSBSim 1.3.3 AeromatiC++ utility. Its full-size defaults produced a 1.37 m fuselage diameter and non-finite drag for this small aircraft. The temporary copy uses the pod diameter, 12% wing thickness ratio and tail geometry from the design. Only the six aerodynamic axes survive. The [model](../dynamics/tern/Tern.xml) uses our mass distribution, propeller station and passive surface gains.

The 36 km/h stall-speed input is an assumption. The drag estimate includes a 0.0258 baseline, 0.004 fixed gear increment and 0.0377 induced factor. Check low-Reynolds-number lift, drag and pitching moments against airfoil data and test the complete aircraft across speed and centre-of-gravity changes before interpreting stability. Ground reactions, landing loads and structural limits are absent.

### Why the last 2,066 rpm need a warning

Advance ratio J is local axial airspeed divided by the product of propeller diameter and revolutions per second. It rises as the propeller slows. The [pinned 18 × 8 tables](https://github.com/JSBSim-Team/jsbsim/blob/66f7fafc07fe13e7ede9db20873030fed2881713/engine/APC_18x8E.xml) end at J = 0.5867. [FGTable](https://github.com/JSBSim-Team/jsbsim/blob/66f7fafc07fe13e7ede9db20873030fed2881713/src/math/FGTable.cpp) holds the endpoint outside the range. Separate rpm corrections still apply. [FGPropeller](https://github.com/JSBSim-Team/jsbsim/blob/66f7fafc07fe13e7ede9db20873030fed2881713/src/models/propulsion/FGPropeller.cpp) evaluates J and load before updating rpm. The CSV records those actual evaluations alongside the resulting shaft speed.

All four powered scenarios remain in range. Only the cut exceeds it, from tick 372 through tick 2,000. At ten seconds J = 1.4311. The model still absorbs 4.01 W at zero input. The table contains only positive power coefficients, so it cannot establish a windmilling equilibrium driven by the airflow. The later speed, thrust and trajectory are conditional on that limitation. Extending the model needs thrust and torque data at high J, including the zero-torque crossing, plus electrical measurements across airspeed.

Energy starts at 177.6 Wh and debits shaft power divided by 0.85 plus a constant 12 W. This ignores voltage sag, temperature and reserves. The brief runs do not establish endurance or physical flight safety.

## One pack for the bench and deck

**Proposal only.** Today the [deck](../world/tempest.cpp) holds Tern at 22.2 V even when empty, limits draw by remaining energy and accumulates used Wh. The [bench](../dynamics/tern/bench.cpp) subtracts Wh after the motor step and stops at depletion. The [instrument exporter](../tools/avionics.py) reconstructs nominal volts and amps from shaft power. Changing the deck alone would leave the battery monitor blind to sag.

### Preserve the existing recordings

Put one stateful `TernPack` beside the shared actuators. Select a model at construction and record it independently of the wing version. Existing tapes and unmarked inputs always select **nominal**. Keep the two legacy arithmetic orders inside the compatibility path. Replacing repeated subtraction with capacity minus accumulated use can change the last bit. Keep the deck’s final partial step and the bench’s stop condition. Check every existing tape, CSV and bus capture byte for byte before enabling another mode.

For **loaded**, use an explicit new tape and private source schema with a parameter-set identifier. Reject missing or unknown parameters. Replay and branch must restore the same pack state. Start both callers from the same charge and feed the same requested shaft power and interval in seconds **before** advancing the aircraft. Apply the delivered power to the motor once. Keep ESC travel, outages and the [receiver interlock](interlock-audit.md) separate. First compare off-grid cut and restart integration against smaller steps. Retain the old sample timing in nominal mode.

### Candidate loaded step

Use the [design](../dynamics/tern/design.json) values of 8 Ah, 12 W hotel load and efficiency η = 0.85. Obtain an open-circuit voltage curve E(q) versus charge fraction q, pack resistance R, current limit Imax and cutoff Vmin from a documented data set before treating them as calibrated. A first study can use labelled synthetic parameters at constant temperature with no regeneration.

1. For a finite positive interval Δt, let P = 12 W + requested shaft watts / η. For R > 0, cap current at the smallest of Imax, q × 8 × 3600 / Δt, E / (2R) and max(0, (E − Vmin) / R). For R = 0 omit the resistance terms. At depletion or below cutoff supply zero. Reject nonfinite or invalid parameters.
2. Bound P by Icap × (E − R × Icap). Solve the low-current root using I = 2P / (E + √max(0, E² − 4RP)), then V = E − RI. This also handles R = 0 for E > 0. Serve hotel demand first. Return at most η × max(0, VI − 12 W) to the shaft, capped by the request. Record unmet demand privately.
3. Decrement q by IΔt / (8 × 3600). Account for chemical draw EI, internal heating I²R, terminal power VI, served hotel load and motor losses separately. Integrate watts over seconds and divide by 3600 for Wh. Define an explicit disconnected output of zero volts and amps while retaining E privately. Agree on cutoff recovery and instrument brownout behavior before connecting that case to aircraft logic. Voltage recovery must never synthesize an enable.

Carry actual terminal volts and amps through the new private bench rows into [instrument sampling](../tools/avionics.py) and the [rig](../tools/rig.py). Disallow nominal reconstruction for loaded rows. Preserve [0x40](first-breath.md#approved-simulation-contract) at 20 Hz with 10 ms conversion delay, invalid until 60 ms, unsigned mV and signed 10 mA counts. Shaft pulses stay separate. No state of charge, limit flags or future data enter the payload.

Acceptance checks should include zero resistance, hotel-only draw, a load step and recovery, clipping at each limit, final partial discharge, empty pack, split-step convergence, energy balance, replay and branch equality, and identical bench/deck results for identical demand histories. Decode actual I²C bytes at each publication. A deliberately sagging case must differ from the nominal control at the expected conversion.

## Proposed board boundary for discussion

Try the [six-instrument prototype and wiring proposal](avionics.md). Abdullah has since chosen the [logical connections](harness.md#agreed-wiring-direction). The [simulation contracts](first-breath.md) now specify timing, encoding and startup. Physical parts and electrical connections remain open. The 200 Hz world clock is independent of sensor conversions.

| Candidate | Physical quantity | Question to settle |
|---|---|---|
| IMU near the centre of gravity | Body rates in rad/s and specific force in m/s², forward/right/down | 200 Hz sample or internal oversampling, sensor alignment, clipping and data-ready timing |
| Pitot and static pressure | Differential and absolute pressure in Pa | 50 Hz conversion, pneumatic lag, negative pressure range and blockage |
| GNSS | Geodetic latitude and longitude, height in m and north/east/down velocity in m/s | 5 Hz fixes, datum, startup delay and loss of fix |
| Optional magnetometer | Body field in µT | 25 Hz sampling and motor interference |
| Power and propeller | Pack V, A and shaft rpm | 20 Hz readings, calibration, saturation and loss of pulses |
| Elevator, two ailerons and rudder | Command to physical angle | Independent channels or paired ailerons, travel, update rate and response to missing commands |
| Speed controller | Command to motor power | Arming, ramp, disconnection and restart behaviour |

The world would model the transducers, mechanics and faults. Abdullah owns flight C and VHDL. Only agreed device observations may cross to the board. Exact attitude, simulation time history, failure labels and packet provenance stay in the observer. The replay should distinguish an old sample, a conversion still in progress and a stopped board without fabricating a reply.

Review ranges, resolution, quantization, latency, boot state, invalid data and failure handling per device. Then agree on device ownership, clock boundaries and tests. A useful first test holds a conversion over a world boundary and observes which value a read returns. The [approved Level 1 criteria](first-breath.md#approved-level-1-criteria) apply to Abdullah’s future controller.

## Reproduce from the repository root

After [portable setup](CLOUD.md), use fresh destinations. The report generator compares two fresh processes per scenario before writing its viewer.

```bash
mkdir -p runs
out=$(mktemp -d runs/tern.XXXXXXXX)
python3 dynamics/tern/geometry.py
ctest --test-dir build/cloud -R '^dynamics\.tern$' --no-tests=error --output-on-failure
python3 tools/tern.py --build build/cloud --output "$out/report"
python3 dynamics/tern/generate.py build/cloud/_deps/jsbsim-src "$out/Tern.xml"
cmp dynamics/tern/Tern.xml "$out/Tern.xml"
```

Open `$out/report/tern.html` locally. For the optional editable scene, GLB and both renders, use Blender 4.3 with the same fresh parent directory.

```bash
blender -b --factory-startup -t 4 --python-exit-code 1 \
  -P dynamics/tern/studio.py -- "$out/studio"
```
