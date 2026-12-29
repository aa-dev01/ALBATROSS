# Manual bench field guide

## Ownership and timing

`World` owns JSBSim, the wind state, actuator state, probe and packet pipeline. `Session` owns the current tape, playback cursor, prior flight and live input. The SDL3 and Dear ImGui display renders the session and requests actions. The board test uses the same world engine in a separate process, with a stricter one-word handshake. Manual and playback sessions never start QEMU.

Each tick is 5 ms. A live frame can cover multiple fixed steps. The display caps wall-time catch-up at 100 ms per rendered frame, so a long desktop stall slows the interactive clock. Focus loss pauses. The automatic Level 0 runner has no rendering dependency or catch-up cap. Host keyboard timing is variable. A tape records the actual command admitted at each simulation tick.

### What the instruments mean

Press **B** after the first sample to enter [Black box](blackbox.md). It pauses at the current tick, traces an airspeed packet back to its physical sample, and lets you replay the original pilot commands with one switch removed.

- The attitude display, heading, clearance, climb and horizontal wind magnitude are observer truth. The left tape is the simulated probe. The right tape shows metres above bare ground. Bank is positive right wing down. Pitch and climb are positive up.
- The graph spans 10 s. Cyan is true airspeed, amber is the probe when a valid packet arrives, purple is the original true airspeed at the same tick after a fork. Before 10 s, replay shows the remaining samples of that window dimmed. Hover to inspect a sample and click to pause at it. Packet age measures transport delay. A frozen measurement can still have a current timestamp.
- **3** or **M** shows the last 30 s of north-up ground track. The grid uses a local tangent-plane approximation referenced to 52.473° N, 13.402° E. Track reports horizontal separation and signed difference in clearance. The Chase badge reports approximate three-dimensional separation. The comparison ends when the original runs out of samples.
- Amber control marks are requested positions. Cyan shows actual normalized input delivered to the model after rate limits. Positive pitch, roll and yaw mean nose up, right wing down and nose right. Keys request ±0.30 pitch, ±0.40 roll and ±0.35 yaw. Release centers the request. Throttle changes by 0.40/s and stays where released. [Dynamics and JSBSim sign conventions](../dynamics/README.md)

On the [electric Cub](tempest.md), the throttle bar shows the rate-limited demand before battery limits. **P** switches between airspeed and the power graph. Cyan gives delivered shaft power, amber gives the power requested by that throttle setting and violet follows the original shaft output after branching. Amber shading marks an empty pack on this graph. The timeline also marks the first tick ending at zero charge.

### Reading a fault

The replay timeline marks the first **changed input tick** of each switch transition in amber. The initial switch configuration is excluded. **J** and **K** step between transitions. A simultaneous change of multiple switches gets one marker. The chart shades the freeze interval even if the arriving packet is missing. The first frozen observation can arrive later. For example, open **Flights → The frozen probe** and press **K** twice. Compare the input at 00:10.005 with the observation eight ticks later. **,** and **.** move one tick at a time.

The speed button cycles through 0.25×, 0.5×, 1×, 2× and 4×. This is the requested pace. The 200 Hz indicator describes the simulation step. Neither is a measured frame rate.

## World and fault switches

The parameters below are **synthetic bench settings**. They have no calibration claim for a particular aircraft. Noise is generated from seed, tick and channel. Toggling one hazard never consumes another channel's next random number.

| Switch | Applied behavior | Limit or interaction |
|---|---|---|
| Gusts | First-order wind in north, east and down. Previous component × 0.985 plus a uniform disturbance with half-width 0.45, 0.45 and 0.22 m/s respectively. | Off clears only this additive disturbance. |
| Airspeed noise | Add independent uniform noise within ±0.45 m/s to true airspeed. | The probe is clamped at zero. |
| Bias drift | Random walk with increments within ±0.008 m/s per tick. | Off clears bias. The walk can continue behind a frozen probe. |
| 40 ms delay | Select the sample eight ticks back from a nine-entry history. | At startup the pipeline contains the warm initial sample. Switching can repeat or skip a sample. |
| Packet loss | Independently invalidate a delivered sample with probability 0.1. | A lost packet is never drawn as zero or joined to the next good sample. |
| Frozen airspeed | Hold the most recent probe value before delay. Continue timestamping packets. | With delay enabled, the flat line begins eight ticks later. |
| Slow aileron | Reduce normalized roll slew from 3.0/s to 0.18/s. | Pitch stays at 3.0/s, yaw at 2.5/s, throttle at 1.25/s. |
| Jammed aileron | Hold the actual roll input at the last applied position. | Takes precedence over the slow limit. Release resumes rate-limited motion. |
| Berlin terrain | Use the 8 m ground grid in JSBSim and check clearance over simplified roofs. | Switch off to restore the 50 m flat field. |
| Wind field | Add a seeded three-axis velocity at the aircraft each tick. | Terrain enables local slope and building influences. See [field guide](berlin.md). |
| Storm cell | Add a moving cloud, outflow and vertical wind over the current field. | Independent of terrain and background wind. Rain affects visibility and sound. [Tempest guide](tempest.md) |
| Thermals | Add four moving columns of rising air with surrounding sink. | Bit 2048. The terrain switch controls the height reference. |
| Gust front | Add a travelling ridge of lift with return flow and horizontal gust. | Bit 4096. Independent of the thermal switch. |
| Wing gradient | Apply a fitted roll rate of the air in the aerodynamic model. | Bit 8192. Uniform gusts have zero slope. [Ocean guide](ocean.md) |

The manual recorder's example enables noise, delay and drift throughout. Gusts run from 6 to 19 s, freeze from 10 to 14 s and loss from 21 to 23 s. A brief fixed right and left stick input follows at 24 and 25 s. There is no state feedback. The separate board test keeps the probe valid and exercises gusts, noise, drift and delay for the whole run.

## Flight tape versions 1 and 2

The ASCII header contains the format tag, model identifier, rate and unsigned seed. Every row has decimal tick and switch mask, 27 IEEE-754 binary64 values as exact hexadecimal bit patterns, the conditional fields below, then decimal source tick and packet validity. Wind field bit 512 uses the existing wind columns. Old recordings replay unchanged. Older executables reject the new switch bits.

| Count | Values in order |
|---:|---|
| 4 + 4 | Commanded then applied pitch, roll, yaw and throttle |
| 4 | Latitude and longitude in degrees, altitude and clearance in metres |
| 4 | Roll, pitch and heading in radians, true airspeed in m/s |
| 6 | North, east and down velocity in m/s, then body p, q and r in rad/s |
| 5 | North, east and down wind in m/s, probe bias and probe speed in m/s |
| 0 or 1 | Clearance over bare ground and selected roofs in m, only with terrain enabled |
| 0 or 8 | Electric only, charge fraction, terminal V, A, shaft W, loss W, cumulative Wh, prop RPM and thrust N |
| 0 or 5 | Storm bit 1024, centre east and north in m, local rain, cloud envelope and flash intensity |
| 0 or 10 | Any of 2048, 4096 or 8192. Nine spatial body-up samples from left to right in m/s, then fitted air roll in rad/s, even with coupling off |

Electric recordings use `ALBATROSS-2` and append `/E48-full-v1` or `/E48-reserve-v1` to the model identifier. Piston recordings retain `ALBATROSS-1`. Ocean rows with terrain and wing data have 42 tokens. A row with all four extensions contains 55 tokens. The power values are step quantities. Charge and cumulative energy are the values at the end of that step.

Saved [Prism](prism.md) variants append ` FRONT n` to the header after the seed. The signed integer n is the displacement in metres along the front normal. Allowed nonzero values are ±6, ±12, ±18 and ±24. Positive integers have no plus sign on disk. A zero displacement always uses the unchanged original header. This extension follows the tape through replay, manual takeover, Black box and timed world windows. The displacement affects only intervals with the gust front enabled.

A final `END n` row and newline must exactly terminate the file. The loader reconstructs the world from the scenario header and inputs. It compares every regenerated row before showing it. This verifies consistency on this build. It does not authenticate origin, capture all hidden state or guarantee identical floating-point math on another computer.

The UI keeps one prior branch in memory. Taking control verifies the prefix again and retains the original recording on disk. A saved branch has its own complete prefix. Its comparison overlay is transient. Loading and forking cost time proportional to the replayed ticks. Recordings use a same-directory temporary file and an atomic no-overwrite hard link. A writable local filesystem supporting hard links is required. There is no forced durability guarantee on power loss.

## Desktop behavior

The [manual start](evidence/manual-start.png) puts the flight keys next to the aircraft. Once a sample exists, that space becomes the airspeed graph. Chase, Attitude and Track share the same six measurements, inspector and transport. Faults stay visible in replay, with a lock and the recorded settings. **Take control** unlocks the switches. **O** opens the built-in example and local recordings. A rejected file leaves the current session intact. Save errors pause the flight and leave the in-memory tape available.

**1** selects Chase. Drag to orbit, scroll to zoom, **R** to reset the camera and map. **F** expands the active view. **C** toggles a clean outside view. **G** controls the [violet ghost](evidence/ghost.png), which fades in after 25 cm of separation and can pass behind the aircraft or leave the camera's field of view. **2** selects the attitude instrument. **F11** toggles fullscreen. **H** opens the control guide. **Tab** enables keyboard focus and pauses the flight so arrow keys do not steer while navigating. **Escape** restores flight keys.

The switch inspector and shared timeline fit a minimum 1080 × 675 logical window. Font and shape sizes follow the viewport and framebuffer scale. The controls have stable Dear ImGui IDs. English labels and custom plotting currently lack a screen-reader equivalent. The Linux build uses the lab's SDL3 and Dear ImGui 1.92 series with OpenGL 3.3 core. The paused app waits for input between periodic refreshes.

The [renderer](../world/scene/scene.cpp) reads the current frame and optionally the original frame at the same tick. The visual Cub's ailerons, elevator and rudder follow applied controls, including rate limits and a jam. It has no access to the board or the integrator. Terrain and buildings share a coordinate system with the optional physical field. [Scene sources, rebuild and limits](../assets/README.md)

The [automated display test](../world/deck_checks.cpp) feeds SDL events between offscreen OpenGL frames, exercises three window sizes, scrubbing, switching a fault, manual flight, saving and reloading, rejecting a corrupt file, graph and event navigation, branching, camera motion, ghost visibility and reset. The visual comparisons allow small rasterization differences at triangle edges. Every saved flight is independently replayed and compared exactly. The [13 s capture](evidence/flight-deck.png) was rendered separately on the native desktop.
