# Inside ALBATROSS

**Start at the cursor.** In Iron Bird at tick 2,500 the total pressure came from tick 1,799. A new measurement of that trapped pressure was sampled at 2,496. Follow those numbers through the project and the separation between flight, instruments and evidence becomes concrete.

## The paths that run today

```text
manual keys / recorded commands + seed + hazard switches
                        │
                        ▼
             Session → World.advance ─── wind, terrain, mechanics, power
                        │                           │
                        └────────── JSBSim ◀────────┘
                                      │
                                private Frame
                               ╱             ╲
                     Tape + replay          observer
                          │               ╱    │    ╲
                       branch        3D deck  audio  bench / CSV

separate Level 0 processes
  diagnostic world → Python runner → PL → ARM echo → PL → runner → world

separate clock study
  QEMU + SystemC or private direct driver ⇄ host coordinator ⇄ window world
                                time and sequence only
```

The desktop never boots QEMU. The timing study uses existing guest diagnostics and open-loop pilot inputs. The echo transports a number. The future aircraft connection must deliver only simulated observations to Abdullah's aircraft and take commanded outputs back. The [simulation interface](first-breath.md) specifies sample formats. The aircraft controller and its live binding remain open.

### Tern A1 design bench

The [native deck](tern-deck.md) selects the same model with `Drive::tern` and a distinct `ALBATROSS-3` tape. [Five independent targets](../dynamics/include/albatross/tern_actuators.hpp) advance in fixed-point travel units. The deck samples pilot targets at 50 Hz. The bench resolves actual falling edges within a step. Only the display links the archived SPI excerpt. [The simulation contract](first-breath.md) records the approved interface and boundaries.

The separate [Tern bench](../dynamics/tern/bench.cpp) advances JSBSim with fixed pilot inputs. Its optional `--sources` CSV is observer-private. The [instrument study](avionics.md) schedules conversions from those rows, then compares two byte-selection policies. A saved SPI prefix supplies timing for a second offline sweep. The native Cub and its tape format are unchanged.

The [IMU bench](imu.md) passes only six quantized codes per conversion to a separate SystemC process. A host test initiator drives the stock SPI controller through AXI-Lite. A world-side device plugin returns one frozen conversion per selection. The data-ready level is separate from the serial pins. The tests compare serial samples to observed AXI completions. No guest or flight-control path is attached.

The [streaming experiment](imu-stream.md) holds each new Tern measurement for one 5 ms step. The observer verifies the previous measurement at the pins and on AXI before granting another world step. Only the fixed host fixtures can suspend their peripheral clocks between requests. The ARM clock coordinator is separate.

The [wiring study](harness.md) uses an offline five-channel pulse tape. The bench consumes the entire schedule before emitting any aircraft state. It preserves independent aileron travel and applies the differential component to the existing aerodynamic model. Only servo motion resolves the pulse time inside each 5 ms step. A separate [I²C probe](../board/i2c_timing.cpp) measures the lab's stock register device with fixed AXI requests. The two experiments share a viewer and run independently.

The [pressure bench](pressure.md) loads two instances of the same world-side device plugin into the I²C engine. They have separate drivers, protocol state and conversions. Both subscribe to the same open-drain nets. A one-shot pitot timer can hold SCL beyond the controller timeout while the barometer continues to convert. The observer checks actual pin changes and AXI receive handshakes against a repeated open-loop flight. This is a fixed capture window with no guest.

The [four-device configuration](shared.md) adds compass and battery instances on the same nets. The host extension accepts one packed measurement per device, up to 48 bits. The battery carries voltage and current only. The original two-device mode remains the default. Both modes use the same auditor to compare pin traffic and controller responses with fresh Tern conversions.

The [signal bench](../board/signal_bench.cpp) preloads time, pin and level triples and records changes on two isolated SystemC signals. At equal times serial precedes shaft in the log. A transition at the right boundary belongs to the next window. The [GNSS study](gnss.md) keeps the sampled waveform separate from private acquisition and availability times. The [shaft study](shaft.md) combines both lines from the same recorded flight and separately compares two synthetic ramps. This fixture has no board peripheral or feedback path.

The [combined rig](rig.md) uses the same SPI and I²C fixture classes on one SystemC timeline. Serial, shaft and all five PWM lines share that timeline. A second fresh JSBSim process must reproduce the source flight from measured PWM edges. Fault settings stay in host test equipment. This two-pass check cannot close a controller loop. The live coordinator and the combined fixture remain separate.

The [output receiver](../dynamics/include/albatross/tern_outputs.hpp) owns the 45 ms deadlines, last valid widths, motor enable and mechanical motion. The rig supplies measured edges and the native deck supplies widths at the scheduled falling edge. The original isolated single-loss harness is a separate reference. A host enable event is independent of every PWM wire. See [timeout and restart](rig.md#motor-interlock).

The [First Breath observer](../world/first_breath.hpp) consumes private world frames. It takes source identity from the host. A [pilot review](first-breath.md#watch-the-first-crossing) reconstructs the tape and reports the first issue. Only an aircraft connection with settled replies can qualify. No such connection is present yet. Never copy the result or observer fields to a sensor or guest.

## Follow the front page through the code

[Prism](../world/prism.cpp) keeps the reference tape and calls `World::advance` on eight fresh integrations, always passing the corresponding recorded input. The [weather model](../world/ocean.cpp) moves the gust front. At a given tick the nine positions give 36 unordered pairs. The largest distance over all common ticks determines the opening frame. The [portable viewer](prism.md#try-it-without-a-build) independently reconstructs those distances from the exported coordinates before sampling the display history. The native and browser views only read the results.

## One tick in the world

1. [Session](../world/session.cpp) admits the pilot command and hazard mask. [World](../world/world.hpp) defines 200 Hz, a 5 ms step and seed 26061948 for the demos. The renderer can present several steps together. It cannot change their duration.
2. [World::advance](../world/world.cpp) checks ranges, applies rate limits and linkage failures, and samples the air at the prior pose and interval start. [Berlin](../world/environment.cpp) provides the ground and roof queries. [Tempest](../world/tempest.cpp) supplies the storm and pack law. [Ocean](../world/ocean.cpp) samples the wing and fits an equivalent air rotation. The city wind and equivalent roll correction are approximations.
3. [Dynamics](../dynamics/dynamics.cpp) feeds JSBSim controls, wind and optional roll correction. Its [unit and sign contract](../dynamics/README.md) is the authoritative conversion point. The world uses SI, local north/east/down velocity and body forward/right/down rates. Map coordinates are east/north. Check altitude versus clearance and degrees versus radians explicitly. The [build](../dynamics/CMakeLists.txt) generates separate piston and electric Cub models from a [pinned archive](../dynamics/jsbsim.cmake).
4. The world records the resulting pose, accelerations, pressure sources, power and clearance. The airspeed probe has separate physical origin, packet creation, delivery and validity. Independent streams use the seed, channel and tick. Preserve this isolation when adding a switch.
5. [Tape](../world/recording.cpp) records inputs and comparison fields. [The deck](../world/display.cpp) and observers can inspect private data. A field in a Frame is never by itself approval to serialize it, expose it to the board or use it for pilot commands.

### Tern airflow and power evidence

The [build](../dynamics/CMakeLists.txt) inserts relative roll rate into the Tern side-force and roll-damping terms. With the gradient enabled, the world subtracts the equivalent air rotation through this model. A Tern recording that uses the change carries `EDDI-airborne-v2` in its `ALBATROSS-3` header. Historical v1 recordings with that switch retain the old observation-only behavior through replay, comparison, branching and stepped execution. Ordinary Tern recordings without the switch keep v1 bytes and allow a fresh branch to use the correction.

The [propeller audit](flight-audit.md) pairs each evaluation with the rpm **before** the 5 ms integration. The resulting rpm is the next input. The first out-of-domain tick stays in the private power observer. Replay recomputes it. Neither this warning nor the tunnel comparison enters aircraft inputs, actuator logic or the Level 1 verdict.

### Receiver event order

The [receiver](../dynamics/include/albatross/tern_outputs.hpp) advances through half-open grants. At the end of a grant the caller can still observe the preceding interval. Every edge, direct width and enable settles a pending timeout before consuming the event. An actual edge pair spanning a trip is discarded. Power restoration requires all five inputs and explicit enable.

The [timing experiment](interlock-audit.md) demonstrates why a 200 Hz flight CSV cannot establish the exact time of a motor cut. Save the original timed events as well. Mean shaft input and microsecond integration are separate controls in the experiment. The world still uses the interval's last actuator state.

## The two lying probes

| Question | Flight deck and Black Box | Iron Bird |
|---|---|---|
| What freezes? | The world airspeed measurement in m/s | Only the total pressure line, with the static line still open |
| How does it travel? | Optional eight-tick delay in a 200 Hz pipeline | 50 Hz sample rate and four-tick transport delay |
| Which experiment? | [Tick 2,001](blackbox.md) starts the demo freeze. The first changed delivery is 2,009. | [Tick 1,800](iron.md) blocks the inlet. The first affected packet arrives at 1,804. |
| Can it change the trajectory? | Fixed pilot commands ignore the airspeed channel. Physical hazards like wind can change the world. | No. [The rack](../world/iron.cpp) rebuilds entirely from replay. Its separate load model uses recorded throttle and RPM. |

The default Iron Bird bench enables only the blockage. The cloud regression enables all eight windows with mask 255. In [the instrument table](../world/iron.hpp), distinguish injection, availability, validity, sample time and origin. A held invalid GNSS fix makes a gap in the trace. A blocked pitot can keep delivering valid packets. Neither is permission to infer a state or command an actuator.

## Replay contract

- [Entry points](../world/main.cpp) include `--record`, `--record-berlin`, `--record-tempest`, `--record-ocean` and `--check`. The [format versions](../world/recording.cpp) identify piston Cub, electric Cub and Tern recordings. A header fixes the model, rate, seed and optional front offset. The footer records the exact number of ticks.
- Floating-point tokens encode binary64 bits in hexadecimal. Playback reconstructs a new World and checks each encoded row. Additional observer sources are recomputed. A matching tape alone cannot validate a new observer, which is why the cloud check also compares the CSV.
- `Session::seek` changes the cursor. `takeOver` recomputes the original prefix, checks equality, keeps the old trajectory as a ghost and permits a new input stream. A new branch cannot resume discarded QEMU processes. Tape publication refuses to overwrite an existing name.
- Use fresh filenames. Keep build identities, asset checksums, model revisions and assumptions with performance reports. When a comparison fails, preserve both outputs and locate the earliest changed input, sample or event. Never round a mismatch away.

## Board time is a separate engineering problem

| Path | Owner of progress | Evidence |
|---|---|---|
| [Level 0](level0.md) | [Runner](../tools/level0.py) holds the world for a validated PL → ARM → PL exchange. [Echo](../board/level0) blocks between words. | [Latest paired result](evidence/level0-after-iron.json). Idle FCLK elision applies to this diagnostic. |
| [Clock study](clock.md) | [Paired hosts](../tools/clock_study.py) account for modeled instructions, AXI waits and idle advances. | [Saved streams](evidence/clock) include historical failures. The same final UART output can hide different interrupted instructions. |
| [Lockstep](lockstep.md) | [Coordinator](../tools/lockstep.py) holds the live board processes, requests one numbered 5 ms step and checks the reply. | [Timing summary](evidence/lockstep.json). An unfinished read can span an intermediate hold. A final stop requires a settled boundary. |
| [Direct experiment](direct.md) | [Private driver](../board/clock/direct.cpp) evaluates the lab model in QEMU. [Comparison](../tools/accelerate.py) audits against the SystemC runs. | [Summary](evidence/direct.json). Reset-only shortcuts cannot be assumed safe on active logic. |

The [QEMU dispatch measurements](dispatch.md) separate active TCG, GP0 setup, model access, timer restart and residual costs. The [host boundary review](host-bridge.md) compares active model builds and maps the first live reader connection. The [loaded battery proposal](tern.md#one-pack-for-the-bench-and-deck) follows voltage from the two current callers to the private sampler and I²C monitor.

QEMU instruction time, SystemC picoseconds, world ticks and wall time are distinct. In the paired clock study, one modeled nanosecond per guest instruction plus measured virtual bus waits and idle time accounts for virtual time. Report host speed, ARM instruction throughput and release latency separately. A [clock patch](../tools/build-clock.sh) belongs to a private host build. Keep the upstream checkout intact.

## Where to make changes

| Concern | Main files | Useful checks |
|---|---|---|
| Flight physics or a new independent hazard | [World](../world/world.cpp), [dynamics](../dynamics), [switches](../world/world.hpp) | [Component invariants](../world/checks.cpp), [tape rejection and replay](../tests/recordings.py) |
| Side-by-side evidence | [Black Box](../world/investigation.cpp), [Prism](../world/prism.cpp), [Iron Bird](../world/iron.cpp) | Repeat identical inputs. Validate the first changed tick and one unaffected channel. |
| Sound and event location | [Sound](../world/sound.cpp), [propagation](../world/acoustics.cpp), [locator](../world/locator.cpp) | [Backtrace experiment](../tools/backtrace.py), deterministic PCM and independent station tests |
| Presentation | [Display](../world/display.cpp), [panels](../world), [scene](../world/scene), [assets](../assets/README.md) | [SDL rehearsals](../world/deck_checks.cpp), actual captures and local listening |
| Board, elapsed time or interrupts | [Host probes](../board), [clock contract](../tests/clock_contract.py), [scorer tests](../tests/gate.py) | Offline capture mutation tests first. Live verification needs the pinned lab and fresh outputs. |

[Build and verification](CLOUD.md) · [Roadmap](ROADMAP.md) · [Evidence log](PROGRESS.md)
