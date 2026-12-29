# ALBATROSS · Flight plan

**Next engineering round — 4, Break the Clock.** First prove the [portable checkout](CLOUD.md) on the host that will run it. The lab is a separate build. A fresh cloud task can immediately investigate the archived evidence below. The aircraft sketch remains open and does not block this work.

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

Use the [stored captures](evidence/clock), [clock study](evidence/clock-study.json), [lockstep summary](evidence/lockstep.json) and [direct comparison](evidence/direct.json). Read their producing code before interpreting them. Inspect the existing [clock viewer](evidence/clock-replay.html) and [contract test](../tests/clock_contract.py) first.

**Proposed first deliverable** — a command-line explanation of the earliest divergent event in two saved clock captures. Show the common prefix, the first changed observation in each comparable stream and the closest preceding synchronization point where the evidence supports it. Compare the original early-irq and late-irq captures, including the differing data on read 23 (0x201 versus 0x265). These historical files have fewer streams than the paired reference. Use identical copies as a control, then corrupt a transaction, remove an event and change a wall timestamp independently. Distinguish missing evidence from measured equivalence. Reuse the existing parsers. Keep the display optional. No guest edits and no new level verdict.

### Then measure and improve

1. Establish whether the host can reproduce the pinned lab and private QEMU builds. Otherwise keep live runs on the laptop. Preserve the SystemC reference, paired clock, stepped direct path and earlier captures.
2. Profile active model evaluation, dispatch, synchronization and I/O separately. Report ARM instructions per host second, simulated speed, p99 release intervals, load and counts. Establish repeatability before attributing speedups.
3. Try one reversible host-side change at a time. Compare all relevant event streams against the reference, including IRQ entry PCs, AXI handshakes, waits, outstanding transfers, pin observations and world bytes. Show the first divergence. A widened timer on the reset fixture has no authority over active RTL.
4. Give Abdullah a visible result. Pick a hold in the scope, show exactly which edges consumed the budget and let him scrub through the same instant in the recorded flight. Display measured pace separately from requested playback rate.

Other useful work while waiting for the aircraft sketch includes documenting airframe mass, inertia and propeller evidence, validating the wing approximation and quantifying terrain registration. Keep these separate from an active timing comparison.

## Round 5 · First Breath

Bring Abdullah's sketch to a design review. For every sensor and actuator agree who owns it, its frame, units, range, conversion, timing, power-up state, missing data, saturation and failures. Define which results are private, what crosses the boundary and how a stopped or late board is reported. Then agree on buses and integration tests. Abdullah implements the brain. We implement the world-side connection. Propose the Level 1 numbers and obtain approval before coding its verdict.

| Flight level | Mission | State |
|---|---|---|
| 0 · The Truth Test | Two identical, ordered diagnostic echo runs, one loaded | Passed for the authorized echo only |
| 1 · First Breath | Straight and level flight | Awaiting the aircraft design and agreed criteria |
| 2 · Stubborn | Hold height and direction in wind | Future |
| 3 · Homecoming | Fly a route over Berlin and return | Future |
| 4 · Touchdown | Take off and land autonomously | Future. Ground contact and landing physics remain open |
| 5 · ALBATROSS | Come home through a storm, failed sensor and dying battery | Future |

Each level gets its own agreement, automatic verdict and replayable explanation. No release number authorizes a flight level. See [progress and retained evidence](PROGRESS.md) before starting a new campaign.
