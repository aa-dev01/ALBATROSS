# ALBATROSS · Remaining work

**Round 18 compared [both shaft timing proposals](docs/shaft-phase.md).** The next integration step is the reader-only review. The only tracked VHDL is the Level 0 echo. TernPack and the live bridge are on hold pending Abdullah’s approval or SPI reader. Level 1 remains open.

[Latest engineering checkpoint](docs/PROGRESS.md#round-10--qemu-dispatch) · [Roadmap](docs/ROADMAP.md) · [Architecture](docs/ARCHITECTURE.md) · [Working agreement](AGENTS.md)

## Where we stopped

- [x] Build the pinned Virtual ZedBoard Lab without root and verify the [cloud setup](docs/CLOUD.md).
- [x] Pass [Level 0](docs/level0.md) for the diagnostic echo. Active flight timing remains unproven.
- [x] Fly the [Tern A1 model](docs/tern.md) with repeatable open-loop inputs. Tern and the Cub each have native manual flight and replay.
- [x] Verify [dedicated SPI, separate DRDY and coherent six-axis reads](docs/imu-stream.md) on the isolated IMU bench.
- [x] Verify [all four I²C devices](docs/shared.md) together, including a held clock and recovery.
- [x] Replay [five independent actuator channels](docs/harness.md) from synthetic pulses, including a late or missing right aileron pulse.
- [x] Replay [GNSS serial](docs/gnss.md) across a 5 ms boundary with valid, missing, incomplete and no-fix messages. Verify recovery.
- [x] Replay [shaft pulses](docs/shaft.md) alongside GNSS. Compare motor cut, a missed turn, a stopped shaft and signal loss.

The [combined rig](docs/rig.md) now checks the open-loop signal paths together. **Level 1 is open.** No integrated aircraft controller has flown. For the last verified test results and GitHub handoff, see [Progress](docs/PROGRESS.md).

## Codex — world and simulation

### Integrate the aircraft

- [x] Check the branch, working tree and latest checkpoint. Follow [Cloud](docs/CLOUD.md) and reuse prepared dependencies. Run `./tools/cloud-test.sh` on a warm checkout.
- [x] Bring the instrument models and mechanical outputs onto one Tern simulation clock. Keep existing isolated benches as regression controls.
- [x] Verify controller reset, invalid startup and signal ordering on the combined fixture.
- [x] Apply [the 45 ms interlock](docs/rig.md#motor-interlock) in the rig and deck. Compare one missed frame, timeout, restored pulses and explicit restart.
- [x] Implement the private [First Breath scorer](docs/first-breath.md#watch-the-first-crossing). Test the boundaries and replay the first issue from an ineligible 60 s control.
- [x] Measure [final SCLK to CS_n hold](docs/imu.md#the-final-falling-edge-must-be-visible-while-selected) and test same-edge retry. Verify [simultaneous timer and pin events](docs/rig.md#an-exact-5-ms-tie) on the combined fixture.
- [x] Separate the [deck archive lookup](docs/tern-deck.md) from session state. Match seed and admitted input history.
- [ ] Attach the [reader alone](docs/host-bridge.md#minimal-live-runner-plan). Trace startup, mid-burst updates, loss, retry and recovery. Replace the fixed archive provider only when verified read traces exist.
- [ ] Bind SPI and DRDY, shared I²C, GNSS, shaft and five output signals to Abdullah’s real aircraft logic. Verify reset and startup ordering again there.
- [x] Accept observed pulse edges for elevator, independent left and right ailerons, rudder and motor. Preserve sub-step timing and compare actual travel against the recorded controls.
- [ ] Connect the [lockstep host](docs/lockstep.md) to the aircraft workload when Abdullah’s implementation is available. Preserve outstanding transactions across holds. Report stalls, disconnects and late responses without inventing replies.
- [ ] Demonstrate one complete path from a sensor conversion through observed bus activity and Abdullah’s output to a mechanical response. Confirm that only agreed observations reach the aircraft.
- [x] Make noise, drift, lag, blocked pressure lines, bus faults, dropped pulses, servo jams and power faults independently switchable. Record seed, inputs and fault timing.
- [x] Bring Tern into the [native manual deck and replay system](docs/tern-deck.md). Preserve Cub recordings. Link a selected flight event to the sensor sample, pin edges, AXI response and actuator motion.
- [x] Replay and branch the integrated recording. Verify identical histories before the changed input and identify the first divergence afterward.

### Model fidelity and timing

- [x] Publish a simulation tour on the private work branch. Connect the nine-flight view to its generating code, independent distance checks and native controls.

- [x] Check timeout priority across half-open grants and all five channels. Quantify energy and rpm errors against [finer integration](docs/interlock-audit.md#a-finer-control).
- [x] Compare direct and LTO model builds with the [stepped SystemC reference](docs/host-bridge.md#active-rtl-experiment). Retain the default driver.
- [x] Measure GP0 setup, timer restart, unassigned time and TCG exits in a separate [QEMU profile](docs/dispatch.md#where-the-dispatch-time-went). Verify both IRQ schedules.
- [x] Run alternating pinned pairs with clock flag caching, deferred packet encoding and buffered traces separately. Repeat with CPU contention.
- [x] Repeat the [cache comparison](docs/cache-repeat.md) against identical-binary pairs. Keep it optional given the loaded variation.
- [x] Propose a [shared Tern pack](docs/tern.md#one-pack-for-the-bench-and-deck) and trace its path through the battery monitor.
- [x] Compare [off-grid losses and restarts](docs/restart.md) at six step sizes. Keep interval energy separate from electrical samples. Retain the published dynamics.
- [ ] Verify a nominal compatibility path for both callers before adding a switchable loaded pack and checking 0x40 against terminal voltage and current.
- [x] Restore the Tern wing gradient, preserve old tapes and measure the paired gust response. Flag out-of-range propeller lookups.
- [x] Compare the model with ten independent UIUC propeller series and APC simulation data. [Reproduce the study](docs/flight-audit.md#reproduce).
- [x] Investigate the [guest-visible interrupt timing split](docs/irq-alignment.md). Separate [active RTL cost](docs/host-bridge.md), [CPU dispatch and logging](docs/dispatch.md) and synchronization. Preserve continuous and stepped references.
- [x] Compare continuous and [stepped IRQ execution](docs/irq-holds.md) with intermediate holds inside the delivery delay.
- [x] Reproduce and address an [initial connection refusal](docs/clock.md#before-the-first-instruction) while the socket is bound but the listener is still starting. Preserve the single connection and simulated start time.
- [x] Run [both IRQ schedules](docs/dispatch.md#check-just-the-two-irq-schedules) independently of the polling and load study. Reject damaged copies.
- [x] Measure how using only the [preceding RPM](docs/shaft-phase.md) changes recorded shaft timing. Preserve the existing recordings.
- [x] Compare the [one-step delay](docs/shaft-phase.md#what-if-every-pulse-arrives-one-step-later) against the original shaft histories. Check the recording horizon and missing-pulse attribution.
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
- [x] For the [synthetic devices](docs/first-breath.md), confirm frames, units, signs, ranges, resolution, clipping, conversion delay, latching, freshness, startup and missing-data behavior for each measurement.
- [x] Accept the simulated GNSS frame, datum, shaft pulse and bus behaviour. Verify startup, loss and recovery on the fixture.
- [ ] Settle live DRDY routing and acknowledgement, recovery ownership, [shaft timing and fault attribution](docs/shaft-phase.md) and electrical behaviour.
- [x] Agree on simulated pulse ranges, surface directions, disabled reset, timeout and explicit restart.
- [ ] Confirm the actual enable source, electrical disconnection behaviour and the simulated global timeout and tie choices against real equipment.
- [x] Document clock boundaries, private observer fields and stop conditions for the host.
- [ ] Review integration traces with the aircraft attached.

## Flight qualification

For **each** level, Codex proposes measurable criteria and Abdullah explicitly approves them before Codex implements the verdict. Preserve the thresholds, produce a flyable scenario and retain a replay explaining the outcome. Only Level 1 currently has approved numerical criteria among the remaining missions.

- [x] Agree on the [Level 1 conditions and bounds](docs/first-breath.md#approved-level-1-criteria).
- [ ] **1 · First Breath.** Demonstrate straight and level flight with Abdullah’s controller.
- [ ] **2 · Stubborn.** Define repeatable wind and gust cases. Hold altitude and direction.
- [ ] **3 · Homecoming.** Specify a Berlin route, navigation tolerances and return conditions. Fly the route and return.
- [ ] **4 · Touchdown.** Codex models runway contact, gear loads, braking and damage. Abdullah implements autonomous takeoff and landing. Verify both.
- [ ] **5 · ALBATROSS.** Validate storm, sensor failure and battery depletion separately, then combine them in the agreed return mission.

## Longer-term work

- [ ] Expand ghost flights and failure reconstruction, Berlin weather and ground effects, physical damage, other aircraft and the ground station.
- [ ] Revisit the [twelve optional experiments](docs/vision.md#twelve-more-experiments) as capacity allows. Keep them separate from flight qualification.

Physical deployment is outside the current scope. Keep [possible hardware correlation and measurement needs](docs/flight-audit.md#ground-evidence-still-needed) as background for interpreting simulation fidelity.

## At every checkpoint

Update these boxes and the next task. Record results, evidence, limitations and reproduction steps in [Progress](docs/PROGRESS.md). Update the [roadmap](docs/ROADMAP.md) when milestones change. Commit source and curated evidence to the private `work` branch, push and verify the remote hash. Keep raw runs, secrets, builds and the sibling lab out of the commit.
