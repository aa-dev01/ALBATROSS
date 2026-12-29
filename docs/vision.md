# The morning Berlin gets two skies

At 05:12 the aircraft crosses the west end of Tempelhof. The picture tears sideways for a moment. The horizon comes back. The airspeed reads 19.9. A gull drops below the wing and disappears into the roofs.

Click the number.

The rain stops in midair. Pull the camera back through the water bead on the probe. Follow a pressure sample down a wire and into the FPGA. A waveform opens on the exact edge where a new packet carried an old value. The packet was valid. The timestamp was fresh. The speed had been wrong for three seconds.

Rewind to the last good sample. Change one thing. Let both aircraft go.

At first it looks like one aircraft. Then a second wingtip emerges. One shadow crosses the runway. The other crosses the fence. At the end, put those two trajectories on a table at HTW, unplug the simulated board, connect a real one, and run the same incident through it.

**That is the intended destination.** Today's working slice includes the lying probe, its packet age, a replayable manual flight and a fork with two aircraft over [a visual model of Tempelhof](../assets/README.md). Water, building interactions, waveform links and the physical board remain future work.

## Who owns what

```text
ALBATROSS                                             Abdullah
┌──────────────────────────┐                         ┌─────────────────┐
│ terrain, air, atmosphere │                         │ VHDL interfaces │
│ JSBSim, power, mechanics │ → simulated instruments →│ and timing      │
│ private physical truth   │                         │        ↕        │
│ actuator dynamics        │ ← commanded outputs ─────│ plain C brain   │
└────────────┬─────────────┘                         └─────────────────┘
             ↓ observation only                              ↓
        replay / instruments / renderer / synchronized event history
```

The arrows across the middle describe ownership. Their protocol is open. The only implemented board exchange carries a temporary diagnostic number. Manual flying drives the mechanical model directly. Later, the board will receive measurements only. The observer may inspect the entire world. The observer must never become an extra source of aircraft data.

**One owner of simulation time.** Advance the environment to the agreed sampling instant. Publish only measurements due then. Wait for the board to reach the next boundary with all due outputs accounted for. Apply the mechanical response and integrate once. A slow host stretches the wait. Keep a visible pace indicator. Never invent a missed board reply to keep a camera moving.

**One irreversible history per flight.** Save seeds, admitted input events, executable and asset identities, clock settings, observations and commands. Keep wall timings out of comparison. Resimulate the prefix before a fork. The first different event matters more than a final position error. Build snapshots only after proving restore equivalence against that slower reference. A physics snapshot alone cannot restore QEMU RAM, VHDL registers, queues and sensor history.

**One visual world with two budgets.** Physics owns the event history. The renderer consumes immutable states and interpolates for presentation. Start with one spectacular square kilometre around Tempelhof. Stream distant Berlin by tile, retain a measured GPU memory reserve on the 8 GB laptop, and profile dawn, rain and low cloud separately. Clouds can use a finer visual field than the wind solver. Where rain is cosmetic, label it in the scenario. Save camera direction and sound cues in a separate director track so a film can be edited without changing a flight.

## Decisions that could break the project

| Risk | Evidence or concern | Next engineering move |
|---|---|---|
| An impressive speed number hides a stalled CPU | [Echo clock vs continuous clock](level0.md) differs by orders of magnitude. | Trace all three clocks and the first work after a blocked read. Establish the budget on a representative workload before promising real time. |
| Two nominally identical interrupts give different answers | [The stock guest read two different counter values](lab-observations.md). | Capture the order of guest idle advance, synchronization and interrupt delivery. Preserve the counter in comparisons. |
| A reproducible aircraft can still be physically wrong | The current Cub uses estimated coefficients and piston propulsion. | Identify an airframe with defensible geometry, inertia, aerodynamic data and propeller measurements. Publish the evidence and uncertainty for each parameter. |
| A noisy gauge looks convincing with the wrong physics | Uniform gusts cannot model one wing entering a shear layer. | Sample a spatial wind field at the airframe. Validate force and moment effects against the chosen model before enabling asymmetric gusts. |
| Replay silently decays as software evolves | Exact floating-point results can change across builds. | Keep old tapes, asset identities and reference builds. Refuse mismatches and report the first divergent tick. |
| A picture leaks the answer into the aircraft | A view needs ground truth. The aircraft never gets it. | Keep the board process on an explicit measurement allowlist and test the boundary when the sketch is ready. |
| A movie consumes all the engineering time | High-detail city data and weather are independent projects. | Give each technical release a visible payoff. Keep the offline film renderer outside the simulation loop. |

## Releases

**0 · Truth.** Run the paired echo, log the evidence, fly the surrogate manually and branch before a fault. Delivered here.

**Before 1.** Resolve the clock problem, improve physical evidence, model independent wind and power sources, and align the visual airfield with a measured ground surface. The first connection review needs Abdullah's sketch of sensing, decisions, driven hardware and failure timing. No assumed bus or packet layout.

**1 through 5.** First breath, stubborn, homecoming, touchdown, ALBATROSS. Each gets its own proposed numbers, explicit agreement, an automated verdict, a flyable scene and a replay explaining the verdict. Later gates remain unwritten. Aircraft control and FPGA behavior belong to Abdullah throughout.

## Twelve more experiments

1. **Berlin's invisible tide.** Replay the same summer afternoon twice, once over concrete and once over grass. Let the heating histories drive an experimental thermal field. Show the difference in accumulated vertical energy under identical stick inputs.
2. **The runway that breathes.** Use a fixed ground camera and a long lens. Sun-warmed concrete bends the apparent image of the far threshold. Compare the optical approach with the surveyed geometry and measure the pixel error. The aircraft never moved.
3. **A storm you can hear in the dark.** [Listening Post](listen.md) lets you mark a power cut by ear at three runway microphones. [Backtrace](backtrace.md) estimates the event from five audio signals and reveals the recorded position. Future work could compare human marks with automatic detections under masking noise.
4. **The shadow clock.** Put a camera on the control tower. Estimate aircraft height from the separation between the aircraft and its moving shadow under a known sun. Let a cloud erase the measurement halfway through the run.
5. **The wind tunnel in reverse.** Fly a manual calibration pass. Give the analyst only a sparse track and instrument history. Let them propose several wind fields that all explain it. Reveal the hidden field and the next flight that would distinguish the candidates.
6. **The field remembers.** Carry soil moisture, puddles and tyre tracks between sorties. Land after three different rain histories with the same final rainfall rate. Watch where the wheels first lose lateral grip. Require a defensible surface model before scoring it.
7. **A second Berlin inside a window.** Build a removable glass façade in a test street. Track direct and reflected paths from a simulated radio beacon to the aircraft. Move one panel by a metre and watch the measurement bias travel across the street.
8. **Ten seconds in a year.** Run an identical ten-second hand-flown pass under 365 solar positions. Stack the scenes into a moving slit photograph. Find the dates when low sun blinds a particular camera exactly at the turn.
9. **The airframe as a musical instrument.** Use measured structural modes to turn propeller orders and air loads into vibration at a mounted camera and microphone. Loosen one simulated mount. Let a change in timbre predict the first unusable image.
10. **A physical table of frozen time.** Print Tempelhof as a relief model. A projector paints the two tracks onto it while a real rotary encoder scrubs the same tick through the bench, the waveform viewer and the projected shadows.
11. **The accident museum.** Every failed flight contributes one physical object to a virtual hangar. Pick up a servo and see the earliest divergence that earned it a place there. Put two objects side by side to find failures that looked identical from the cockpit.
12. **The impossible group photograph.** [Prism](prism.md) now puts nine independently integrated flights into one camera and lets you take over any one of them. The initial sweep uses chosen gust offsets and colours by offset. Future work includes measured uncertainties and colouring each wingtip by the first divergent measurement.

Each idea starts as a separate, switchable experiment. The evidence should tell a user which effects are measured, estimated or visual only.
