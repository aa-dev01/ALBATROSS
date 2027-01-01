# First Breath · interface review

**Approved for simulation by Abdullah, 31 December 2026.** This contract supersedes the earlier provisional device tables. Physical components, pins and aircraft implementation remain open. The [four recorded trials](rig.md) exercise a simulation interface. They make no flight qualification or physical safety claim.

## Who owns what

- ALBATROSS owns the airframe, atmosphere, battery, transducers, line drivers on the device side, mechanical response and private recorder. The simulation owns time.
- Abdullah owns all aircraft VHDL, acquisition and output logic, the PL to ARM interface, drivers, flight C, estimation, control decisions and fault responses. The stock controller test initiators are removable laboratory equipment.
- The aircraft can observe only the agreed lines and the state it computes itself. The recorder can inspect the complete world, conversions, fault labels, timestamps, edge identities, bus transactions and actual travel. No recorder field, verdict, exact altitude, true airspeed, injected fault flag or future sample is an aircraft input.

## Approved simulation contract

Body axes are forward, right and down. Gyro rates are right-handed. Linear acceleration is specific force at the model CG. Pressure is in pascals. Position is geodetic. Velocity uses local north, east and down. Acquisitions start on the first positive multiple of their period. Times below are in simulation milliseconds. First ready excludes wire time. Fields use nearest rounding with ties to even, saturating integer representation, big-endian byte order and two’s complement for signed values. The observer retains clipping. The GNSS and slow sensor studies reject clipped source recordings. No saturation or error handling decision is implied for flight code.

| Device | Connection toward aircraft | Value and scale | Rate · conversion · first ready |
| --- | --- | --- | --- |
| [IMU](imu.md#bench-contract-for-review) | Dedicated SPI mode 0, 25 MHz in the fixture, independent active-high DRDY | 3 signed 16-bit rates at 1/64 °/s, 3 signed 16-bit specific forces at 1/256 m/s² | 200 Hz · 5 · 10 |
| [Pitot](shared.md) | Shared I²C 0x28 | Signed 16-bit differential, 0.25 Pa | 50 Hz · 20 · 40 |
| [Barometer](shared.md) | Shared I²C 0x76 | Unsigned 20-bit static in three bytes, 0.25 Pa | 50 Hz · 30 · 50 |
| [Compass](shared.md) | Shared I²C 0x1E | 3 signed 16-bit body components, 0.01 µT | 25 Hz · 10 · 50 |
| [Battery](shared.md) | Shared I²C 0x40 | Unsigned 16-bit 1 mV and signed 16-bit 0.01 A, positive on discharge | 20 Hz · 10 · 60 |
| [GNSS](gnss.md#provisional-wire-format) | Receive only, 115200 baud 8N1 | 3 signed 32-bit latitude, longitude and model ASL at 10⁻⁷ degree and 1 cm. 3 signed 16-bit velocities at 1 cm/s | 5 Hz · 120 · 320 |
| [Shaft](shaft.md) | Discrete input, idle low | One 500 µs high pulse per positive revolution | Event driven, first full turn from zero phase |

The [range table](avionics.md#one-page-interface-proposal) covers quantization limits. Its early battery group included speed. Only voltage and current share the battery payload here.

### Startup, reads and failure

| Path | Normal behaviour | Loss and recovery experiment |
| --- | --- | --- |
| SPI | Active-low reset releases MISO and clears ready. Select low latches a 13-byte reply. Command 0x80 clocks status bits valid, unread and overlap, then all six axis words. DRDY remains set if a newer conversion arrives during a read. | Invalid zeros before the first publication. A missed acquisition can leave a valid old word with unread clear. A subsequent conversion replaces it. |
| I²C | One pair of resolved open-drain lines at 400 kHz. Pointer zero, repeated START, status then data, final NACK and STOP. Snapshot at falling edge after read address ACK. | Invalid zeros before first data. A blocked tube can stay valid. A missing address and a held clock are distinct. Timeout cannot release a second driver. The fixed host retries on its scheduled requests. |
| GNSS | Idle high. Synthetic 24-byte A5 5A frame with length, flag, position, velocity and CRC. Transmit immediately or 3 ms after publication. | Intact no-fix, silence and truncation have different waveforms. The next intact valid message can be verified independently. |
| Shaft | A rising edge marks a turn. High intervals may span grants. | One missed pulse can halve apparent speed. A disconnected low line and a stopped shaft can be identical. No valid new period follows from silence alone. |

### Five output channels

The [airborne fixture](harness.md#why-the-sign-changed) starts centred at 30% motor, already enabled. Each signal uses 1–2 ms high pulses at 50 Hz. The surface centre is 1.5 ms. Motor request spans zero to full scale. Width is admitted on the falling edge. Each channel has its own actual travel and target. Independent left and right travel feeds one equivalent aerodynamic roll input.

| Longer pulse | Positive motion | Range | Slew bound |
| --- | --- | --- | --- |
| Elevator | Nose up | ±20° | 60°/s |
| Left aileron | Trailing edge down | ±18° | 54°/s |
| Right aileron | Trailing edge up | ±18° | 54°/s |
| Rudder | Nose right | ±25° | 62.5°/s |
| Motor | More shaft input | 0–900 W | 1.25 full ranges/s |

**Approved simulation reset and loss policy.** Start centred and motor disabled. Require an explicit enable before applying motor power. Hold a target for one missed frame. At 45 ms without a valid pulse, request centred surfaces and disable the motor. Require explicit re-enable after loss.

The [simulated receiver](../dynamics/include/albatross/tern_outputs.hpp) uses these implementation choices for the bench and deck. A timeout on **any** channel cuts power immediately, discards pending pulses and moves every surface toward centre at its normal rate. Pulses outside 1,000–2,000 µs cannot refresh a deadline. An expiry wins an exact tie with a falling edge. The next complete set of five fresh valid widths restores surface control. An early enable request has no effect. A subsequent explicit enable lets the motor ramp up from zero. The test supplies that event separately. Physical enable wiring and the response of real servos and ESCs remain open.

See [what happens at the exact deadline](interlock-audit.md) and how the 5 ms integration changes the energy delivered during the cut. Try the [timeout and restart pair](rig.md#motor-interlock) or compare `./fly tern-timeout` with `./fly tern-reenable`. Both have a normal pulse train again at 1.040 s. Only the second receives an enable at 1.080 s.

## Clock and integration checks

The replay rig advances in 5 ms grants. Output edges belong to the half-open interval starting at the left boundary. Do not lose a partial pulse, byte, sensor snapshot or pending bus operation when pausing. The independent [live diagnostic coordinator](lockstep.md) demonstrates holding a GP0 transfer. The fixed rig has no such guest. In particular, its shaft interpolation uses the next motion endpoint. For live operation choose between using already known speed for the next interval and delivering reconstructed edges one step later. Both change timing. The [offline comparison](shaft-phase.md) found an extra turn with held speed and [a pending final pulse](shaft-phase.md#what-if-every-pulse-arrives-one-step-later) with delayed reporting. The live choice remains open.

1. Recheck reset, idle states and the first valid conversion with Abdullah’s logic attached. Confirm line and interrupt routing, clock domains, reset ownership, power rails, grounding and pin assignments before hardware use.
2. Repeat a crossing burst, blocked I²C, partial serial message and missing pulse. Capture acknowledged data and all five outputs. Remove the fixed host initiators for this run.
3. Follow a conversion through observed pins, AXI, Abdullah’s output, measured pulse width and actual motion. Compare history up to a single changed input with a fresh reconstruction.
4. Commit a world step only for the expected sequence and settled simulation boundary. On a stalled peer, malformed, missing, duplicate or wrong-boundary response, preserve the last settled state and outstanding work, report the cause and stop. A slow host can report wall-clock lateness separately. Never manufacture an aircraft reply. A lost process requires a fresh replay.
5. Check loaded and unloaded traces and report simulated speed, ARM instruction throughput and latency distribution separately. Neither the parked fixture nor the echo predicts the active deadline.

## Approved Level 1 criteria

Start airborne over Tempelhof, still air, 300 m AGL, 18 m/s true airspeed, heading 270°, wings level and initial pitch about 2°. Use the existing aircraft initialization and no injected faults. The qualifying aircraft must run Abdullah’s implementation on the virtual board. No pilot tape, test initiator or hidden stabilizer may supply decisions.

| Quantity | Requirement at every sample |
| --- | --- |
| Duration and sequencing | 60 s at 200 Hz, exactly 12,000 ordered samples |
| Altitude | Within ±10 m of initial model ASL altitude |
| Heading | Shortest angular distance to 270° at most 5° |
| Bank and pitch | Absolute bank and absolute pitch each at most 10° |
| True airspeed | 14 through 24 m/s inclusive |
| Integrity | No ground contact, missing replies or simulation failures |

These bounds separate a small attitude correction from a sustained turn or climb. The speed limits are mission bounds, with no validated stall margin. The [private scorer](../world/first_breath.hpp) retains the first issue and its tick. It allows a 10⁻⁶ round-trip tolerance only for the initial AGL, speed and heading. The bounds above apply directly to subsequent samples. A qualifying source requires the trusted aircraft connection, one settled reply per sequence at its expected simulation boundary, and clean termination. The [unit fixtures](../tests/first_breath.cpp) exercise that path with synthetic data. There is no live aircraft binding yet. The diagnostic echo has separate [Level 0 rules](level0.md).

## Watch the first crossing

Open [the one-second excerpt](evidence/first-breath.html) locally and click **Last inside**, then **+5 ms**. Or run `./fly first-breath` to open the full flight paused at the first issue. Use comma and period to step. The compass reads 265° in both frames. In the paused chase view, read the six-decimal heading and signed west error below the aileron travel. **Inside** and **outside** refer only to the heading bound. The fixed pilot holds the surfaces centred and the motor input at 30%. With a growing left bank the aircraft turns south of west.

| Tick | Time | Heading | Deviation from west | Bank | Pitch | ASL change | True airspeed |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 805 | 4.025 s | 265.006457° | −4.993543° | −5.656° | −4.279° | −6.428 m | 23.369 m/s |
| 806 | 4.030 s | 264.993582° | −5.006418° | −5.662° | −4.267° | −6.436 m | 23.373 m/s |

![Paused native replay with the precise west error at tick 806](evidence/first-breath.png)

All 12,000 samples were reviewed. Heading crossed first. **INELIGIBLE** describes the pilot source regardless of how well it flies. An exact replay is required before review. A successful command exit means the report completed. No recording can request board eligibility.

```sh
mkdir -p runs
out=$(mktemp -d runs/breath.XXXXXXXX)
build/cloud/albatross --record-tern-neutral "$out/control.alb"
build/cloud/albatross --review-level1 "$out/control.alb"
python3 tools/first_breath.py build/cloud/albatross "$out/control.alb" > "$out/replay.html"
cmp "$out/replay.html" docs/evidence/first-breath.html
ctest --test-dir build/cloud -R '^(level1|tern[.]output)' --no-tests=error --output-on-failure
```

[The regression](../tests/level1.py) creates two fresh controls, compares all bytes, checks both sides of the crossing and rejects a tampered heading. The standalone viewer uses the scorer’s first issue and the recorder’s binary64 fields. It rounds displayed values only.
