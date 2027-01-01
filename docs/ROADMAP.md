# ALBATROSS · Flight plan

**Round 18 compares both shaft timing proposals. Level 1 awaits Abdullah’s controller.** See the [remaining work by owner](../TODO.md). Start with the [Tern A1 proposal](tern.md) and its open-loop flight study. Round 4 delivered the [first divergence inspector](clock.md#compare-saved-captures) and [polling study](polling.md). First prove the [portable checkout](CLOUD.md) on each new host. The lab is a separate build.

## What we are trying to build

A winged UAV crosses Tempelhof in a storm. A pressure reading goes stale. The actuator hesitates. The aircraft either gets home or it doesn't. Rewind to the last good sample. Follow it through the programmable logic, the ARM instruction and the mechanical response. Change one thing and fly both histories together.

Today we can do several parts of this separately. The aircraft still flies from recorded or manual inputs. No end-to-end flight controller exists. [The vision](vision.md) keeps the larger experiments alive. [The project brief](../ALBATROSS_PROMPT.md) belongs to Abdullah. [AGENTS.md](../AGENTS.md) preserves the later decisions.

## What has already flown

These are engineering releases. Flight qualification levels are listed separately below.

| Milestone | What to try locally | What the result means |
|---|---|---|
| Foundations | [Demo](bench.md) · `./fly demo` | Fixed-step JSBSim, a 60 s manual-input recording, seed, replay, branch and ghost. |
| Board experiments | [Level 0](level0.md) · [Clock](clock.md) · [Lockstep](lockstep.md) · [Direct](direct.md) | The echo passed. The host can hold an unfinished read over a world boundary. Active execution is still slow. |
| Berlin and Tempest | [Berlin](berlin.md) · [Tempest](tempest.md) · `./fly tempest-demo` | Measured terrain and simplified roofs, synthetic weather, electrical limits, windmilling and depletion. |
| 1 · Black Box | [Open the case](blackbox.md) · `./fly blackbox` | Remove the freeze. Find the first different delivered packet at tick 2,009. The aircraft paths coincide because the pilot inputs are fixed. |
| 2 · The Invisible Ocean | [Cross the gust front](ocean.md) · `./fly ocean-demo` | Nine wing stations expose a gradient. Inspect the equivalent roll input and its limits. |
| Bonus · Prism | [Split the sky](prism.md) · `./fly prism` | Nine full integrations, same stick, different front offsets. Take over a chosen trajectory. |
| Bonus · Listening Post | [Listen from the runway](listen.md) · `./fly listen` | The motor is already off while the sound is still travelling. |
| Bonus · Backtrace | [Reconstruct the cut](backtrace.md) · `./fly locate` | Estimate the event from five WAVs. Delay one station by 20 ms and inspect the altitude error. |
| 3 · Iron Bird | [Instrument bench](iron.md) · `./fly iron` | Eight simulated devices, 24 signals and independent five-second injections. Replay only. The pressure and load models are provisional. |

## Round 4 · Break the Clock

**Find the nanosecond we cannot afford to skip.** Make the active virtual board faster while preserving what the guest, bus and world actually observe.

The [direct driver](direct.md) completed one second of stepped reset-only compute in 3.196 s with p99 25.57 ms. Active polling took 830 ms for just 20 simulated ms. The [clock study](clock.md) found an interval change that altered the interrupted instruction while the first counter read stayed the same. A fast end time and a familiar UART message can hide a different program.

### First cloud task after checkout verification

**Delivered.** The inspector reads the [stored captures](evidence/clock) directly. For context see the [clock study](evidence/clock-study.json), [clock viewer](evidence/clock-replay.html), [lockstep summary](evidence/lockstep.json) and [direct comparison](evidence/direct.json).

Run `python3 tools/clock_diff.py` to find the first change in the original early-irq and late-irq captures. The [comparison guide](clock.md#compare-saved-captures) connects ACK 61 to read 23 (`0x201` versus `0x265`). The [offline tests](../tests/clock_diff.py) cover identical copies, corrupt transactions, missing events, partial evidence and changes in host time. The [live test](../tests/clock_contract.py) checks the separate 3,990 versus 3,991 ns case.

### Measured results

The pinned lab and private QEMU builds ran without root. Both [CPU fixtures](cpu.md#cloud-reproduction) match their original ELF hashes. The [first cloud baseline](direct.md#cloud-reproduction) matched all 12 pairs. [Repeated polling](polling.md) identified a large wait for peer readiness. Sharing a logical CPU cut median SystemC wall time by 64% on this host. It remains optional.

Open [the scope](evidence/poll-scope.html) and move from 10 ms to 10 ms + 10 ns. The recorded world advances while the FPGA owes one read. The viewer separates host pace from playback rate. Active polling is still far from real time. Preserve these references for further host experiments. No widened active timer or new flight-level verdict was introduced.

Independent work includes checking the wing approximation and quantifying terrain registration. Keep these separate from an active timing comparison.

## Round 5 · First Breath

Start with [the first heading crossing](evidence/first-breath.html) or `./fly first-breath`. The [observer](first-breath.md#watch-the-first-crossing) grades the 60 s control as ineligible. The [interlock comparison](rig.md#motor-interlock) shows why restored pulses alone cannot restore power. The next integration step needs Abdullah’s aircraft implementation and a live binding for the agreed lines.

Abdullah commissioned an original concept. The [Tern A1 design](tern.md) includes geometry, mass and inertia estimates, a JSBSim bench and candidate instruments. Abdullah approved dedicated SPI, a separate ready signal and a coherent IMU burst. The [device and pin replay](imu.md) cover the stock SPI model, a SystemC ready signal and the AXI read response. The [streaming study](imu-stream.md) verifies 2,000 reads in ten seconds of open-loop flight with a missed conversion and recovery. The aircraft-side interrupt path is open.

Abdullah chose one shared I²C bus for pressure, compass and battery, GNSS serial, a separate shaft pulse input and five outputs with independent ailerons. The [wiring study](harness.md) compares a late pulse with an omitted one and measures the stock I²C timeout. The [pressure study](pressure.md) demonstrates coherent reads, address NACK, a stretched clock, shared timeouts and recovery with two world-side devices. The [four-device bench](shared.md) adds the compass and battery monitor, checks simultaneous conversions and follows seven blocked requests through recovery. The [GNSS prototype](gnss.md) checks timed serial frames across clock boundaries and after loss. The [shaft prototype](shaft.md) compares a lost pulse, motor cut and sustained silence. The [combined rig](rig.md) checks the stock controllers, all seven discrete lines and measured actuator replay together. The aircraft-side connection requires Abdullah’s implementation. [Tern now flies in the native deck](tern-deck.md). Abdullah approved [the synthetic devices, reset and loss policy and Level 1 limits](first-breath.md). Preserve these decisions. Aircraft implementation belongs to Abdullah.

## Round 6 · Flight dynamics audit

[Compare the three rotor predictions](evidence/flight-audit.html). The independent tunnel data disagree with both simulations about the direction of the initial rpm change. The [audit](flight-audit.md) also restores the Tern gust response and exposes propeller table limits. Obtain measurements for the actual installation before selecting replacement coefficients. Continue the [ground evidence review](flight-audit.md#ground-evidence-still-needed) independently of flight scoring.

## Round 7 · The last microsecond

[Step across the deadline](evidence/last-microsecond.html). The simulated receiver enforces timeout priority for callers resuming at an interval boundary. The [resolution study](interlock-audit.md) isolates the energy error in the 200 Hz dynamics. Retain the original path and raw edges when investigating finer power integration. The independent propulsion discrepancy remains open.

## Round 8 · One pilot, nine flights

Abdullah wants a simulation people can explore and inspect on GitHub. Start at [the front page](../README.md), open [Prism offline](prism.md#try-it-without-a-build) and follow each result to the code and independent check. The [gallery](GALLERY.md) preserves the full experiment guides. Real aircraft deployment is outside the project goal. Model limitations remain part of the evidence.

## Round 9 · Host boundary review

The [active RTL study](host-bridge.md) retains the original clock path after an inconclusive optimization. The stock SPI controller gives 70 ns of deselect hold. The combined fixture checks a device timer and three edges at an exact grant boundary. Bind the first reader when available, then progress from acquisition to observed output and mechanical feedback. The [pack proposal](tern.md#one-pack-for-the-bench-and-deck) preserves the reference path.

## Round 10 · QEMU dispatch

The [pinned study](dispatch.md) splits CPU time from elapsed time for one active diagnostic. All three isolated changes retained the recorded observations. Only the cached clock setting won every unloaded pair.

## Round 11 · Cache repeat

The [repeat](cache-repeat.md) found a median 12.51% reduction in unloaded wall time. Under load even identical builds differed by a median absolute 14.12%. Cache stays optional.

## Round 12 · Cut and restart

The [restart study](restart.md) replays five loss and enable timings. Averaging power preserves commanded shaft energy but can move the next current reading by 15 counts. Keep both the current dynamics and the instantaneous acquisition path. Revisit peak loads and moving surfaces independently.

## Round 13 · Same bus, different instruction

[Compare the two captures](irq-alignment.md). Three sync intervals reproduce both UART and bus bytes while interrupting a different instruction. The measured 3,990 ns gap and the 11-instruction compute loop explain the first interrupted address across 81 settings. This prediction is specific to the diagnostic.

## Round 14 · Observer timing

[Look at GP0 request 180](irq-holds.md). The 8 ns hold grid misses an IRQ assertion that lands on the 10 ns grid. Record both clocks and compare with an uninterrupted control.

## Round 15 · Before the first instruction

The [startup check](clock.md#before-the-first-instruction) separates socket creation from listening. The private worker can wait for the initial listener and still rejects a lost session. Both IRQ studies retained all their observations.

## Round 16 · Two schedules

Use the [14-boot check](dispatch.md#check-just-the-two-irq-schedules) to compare both IRQ schedules after a host change. The full timing experiment keeps its original workload and verification requirements.

## Round 17 · One more turn

Using the previous RPM for each interval [adds one pulse](shaft-phase.md) to the synthetic stop. The powered roll keeps its turn count but 57 rises move to a different world step.

## Round 18 · A pulse in transit

[Delaying the report](shaft-phase.md#what-if-every-pulse-arrives-one-step-later) preserves periods while changing startup, omission timing and end-of-record counts. Both timing options remain offline studies. The [reader-only plan](host-bridge.md#minimal-live-runner-plan) awaits Abdullah’s approval or SPI reader. TernPack is still on hold.

## Flight qualification

| Flight level | Mission | State |
|---|---|---|
| 0 · The Truth Test | Two identical, ordered diagnostic echo runs, one loaded | Passed for the authorized echo only |
| 1 · First Breath | Straight and level flight | Private scorer tested. Pilot recording ineligible. Aircraft logic, binding and qualification pending |
| 2 · Stubborn | Hold height and direction in wind | Future |
| 3 · Homecoming | Fly a route over Berlin and return | Future |
| 4 · Touchdown | Take off and land autonomously | Future. Ground contact and landing physics remain open |
| 5 · ALBATROSS | Come home through a storm, failed sensor and dying battery | Future |

Each level gets its own agreement, automatic verdict and replayable explanation. No release number authorizes a flight level. See [progress and retained evidence](PROGRESS.md) before starting a new campaign.
