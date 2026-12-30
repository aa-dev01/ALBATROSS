# ALBATROSS · Remaining work

**Resume here — Round 5, First Breath.** The next task is the world-side GNSS serial prototype. Follow it with the independent shaft pulse input. Neither needs Abdullah’s flight code to get started.

[Latest engineering checkpoint](docs/PROGRESS.md#round-5--four-instruments-one-clock) · [Roadmap](docs/ROADMAP.md) · [Architecture](docs/ARCHITECTURE.md) · [Working agreement](AGENTS.md)

## Where we stopped

- [x] Build the pinned Virtual ZedBoard Lab without root and verify the [cloud setup](docs/CLOUD.md).
- [x] Pass [Level 0](docs/level0.md) for the diagnostic echo. Active flight timing remains unproven.
- [x] Fly the [Tern A1 model](docs/tern.md) with repeatable open-loop inputs. The native deck still flies the Cub.
- [x] Verify [dedicated SPI, separate DRDY and coherent six-axis reads](docs/imu-stream.md) on the isolated IMU bench.
- [x] Verify [all four I²C devices](docs/shared.md) together, including a held clock and recovery.
- [x] Replay [five independent actuator channels](docs/harness.md) from synthetic pulses, including a late or missing right aileron pulse.

The benches run separately. **Level 1 is open.** No integrated aircraft controller has flown. For the last verified test results and GitHub handoff, see [Progress](docs/PROGRESS.md).

## Codex — world and simulation

### Next session

- [ ] Check the branch, working tree and latest checkpoint. Follow [Cloud](docs/CLOUD.md) and reuse prepared dependencies. Run `./tools/cloud-test.sh` on a warm checkout.
- [ ] **GNSS serial.** Start with the [existing conversion schedule](tools/avionics.py) and [serial proposal](docs/harness.md#remaining-signals-and-review). Document a provisional frame, units, datum, fix validity, baud rate and byte order.
- [ ] Emit timed serial data from a repeated Tern recording. Preserve acquisition, fix availability and last stop-bit times separately in the observer.
- [ ] Compare clean reception with startup without a fix, a missing message, a truncated frame and recovery. Trace a frame across a 5 ms boundary. Keep truth and fault labels private.
- [ ] **Shaft pulses.** Extend the [existing edge estimates](tools/harness.py) to a world-side signal. Preserve phase between steps. Compare a running motor, coasting propeller, stopped shaft and lost pulses.
- [ ] Give each prototype a reproducible test and a replay showing the first affected event. Distinguish generated waveforms from any traffic actually observed on the board.

### Integrate the aircraft

- [ ] Bring the instrument models and mechanical outputs onto one Tern simulation clock. Keep existing isolated benches as regression controls.
- [ ] Expose the simulated SPI pins and DRDY, shared I²C nets, GNSS receive line and shaft input to the agreed board boundary. Verify reset and startup ordering.
- [ ] Accept observed pulse edges for elevator, independent left and right ailerons, rudder and motor. Preserve sub-step timing and compare actual travel against the recorded controls.
- [ ] Connect the [lockstep host](docs/lockstep.md) to the aircraft workload when Abdullah’s implementation is available. Preserve outstanding transactions across holds. Report stalls, disconnects and late responses without inventing replies.
- [ ] Demonstrate one complete path from a sensor conversion through observed bus activity and Abdullah’s output to a mechanical response. Confirm that only agreed observations reach the aircraft.
- [ ] Make noise, drift, lag, blocked pressure lines, bus faults, dropped pulses, servo jams and power faults independently switchable. Record seed, inputs and fault timing.
- [ ] Bring Tern into the native manual deck and replay system. Preserve Cub recordings. Link a selected flight event to the sensor sample, pin edges, AXI response and actuator motion.
- [ ] Replay and branch the integrated recording. Verify identical histories before the changed input and identify the first divergence afterward.

### Timing and physical validation

- [ ] Investigate the [guest-visible interrupt timing split](docs/clock.md). Separate active RTL cost, CPU dispatch, synchronization and logging. Preserve continuous and stepped references.
- [ ] Measure the active aircraft workload unloaded and under load. Report ARM throughput, simulation rate and tail latency separately. Recheck Level 0 if its execution path changes.
- [ ] Validate Tern mass, centre of gravity, inertia, low-speed aerodynamics and stability against independent evidence. Check packaging and the avionics power budget.
- [ ] Extend the [propeller data](docs/tern.md#why-the-last-2066-rpm-need-a-warning) beyond the current table limit. Validate motor, ESC, pack sag, discharge and temperature behavior.
- [ ] Validate unequal aileron forces and moments beyond the differential approximation. Check servo delay, backlash, travel and jam behavior.
- [ ] Check terrain and runway registration, pressure-port placement, sensor alignment, wind gradients and the equivalent roll model. Label estimates and visual-only effects.
- [ ] Exercise the native display, controls and audio on suitable hardware. Keep rendering and sound downstream of physics.

## Abdullah — aircraft implementation

- [ ] Write the VHDL for coherent IMU acquisition and DRDY handling.
- [ ] Write the shared I²C acquisition logic for pitot, static pressure, compass and battery. Handle unavailable data, NACK, timeouts and recovery.
- [ ] Implement GNSS reception and shaft edge capture after signal review.
- [ ] Implement the five output channels, reset behavior and agreed motor interlocks.
- [ ] Define the PL-to-ARM register interface, interrupts and buffering. Write the board-specific drivers and diagnostics.
- [ ] Write portable flight C for sensor interpretation, estimation, control and flight decisions. Keep hardware access separate.
- [ ] Extend the aircraft logic through wind, navigation, takeoff, landing and degraded operation as the flight levels progress.

Codex can review designs, traces and code, explain concepts and build world-side tests. Abdullah owns all aircraft C and VHDL, including any temporary implementation.

## Joint decisions before freezing the interface

- [ ] Review [the agreed wiring](docs/harness.md#agreed-wiring-direction). Choose device-specific addresses, pin assignments, electrical levels, rails, grounding and reset ownership.
- [ ] Confirm frames, units, signs, ranges, resolution, clipping, conversion delay, latching, freshness, startup and missing-data behavior for each measurement.
- [ ] Settle DRDY routing and acknowledgement, shared-bus recovery, GNSS framing and datum, tachometer polarity and pulses per revolution.
- [ ] Agree on pulse ranges, surface directions, arming, disarming, power loss, sustained signal loss and restart behavior.
- [ ] Document clock boundaries, private observer fields and what counts as a stopped board. Review integration traces together.

## Flight qualification

For **each** level, Codex proposes measurable criteria and Abdullah explicitly approves them before Codex implements the verdict. Preserve the thresholds, produce a flyable scenario and retain a replay explaining the outcome. These mission descriptions are not approved numerical criteria.

- [ ] **1 · First Breath.** Agree on start conditions, duration, altitude, heading and attitude bounds. Demonstrate straight and level flight.
- [ ] **2 · Stubborn.** Define repeatable wind and gust cases. Hold altitude and direction.
- [ ] **3 · Homecoming.** Specify a Berlin route, navigation tolerances and return conditions. Fly the route and return.
- [ ] **4 · Touchdown.** Codex models runway contact, gear loads, braking and damage. Abdullah implements autonomous takeoff and landing. Verify both.
- [ ] **5 · ALBATROSS.** Validate storm, sensor failure and battery depletion separately, then combine them in the agreed return mission.

## Longer-term work

- [ ] Expand ghost flights and failure reconstruction, Berlin weather and ground effects, physical damage, other aircraft and the ground station.
- [ ] Plan hardware correlation with STM32 and the physical ZedBoard. Keep simulation evidence distinct from real flight safety.
- [ ] Revisit the [twelve optional experiments](docs/vision.md#twelve-more-experiments) as capacity allows. Keep them separate from flight qualification.

## At every checkpoint

Update these boxes and the next task. Record results, evidence, limitations and reproduction steps in [Progress](docs/PROGRESS.md). Update the [roadmap](docs/ROADMAP.md) when milestones change. Commit source and curated evidence to the private `work` branch, push and verify the remote hash. Keep raw runs, secrets, builds and the sibling lab out of the commit.
