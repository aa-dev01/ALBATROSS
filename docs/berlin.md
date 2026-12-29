# Berlin terrain and wind field

**28 December 2026 · Manual flight experiment**

Start with `./fly berlin`. The plane is paused after the first 5 ms sample with both world switches on. Press **Space** to fly. For a repeatable comparison, open `./fly berlin-demo`, play a few seconds, pause and **Take control**. Turn off **Wind field** and resume with the same stick positions. Press **3** to compare paths, or **G** in Chase to hide and reveal the original. The default `./fly` and `./fly demo` retain the flat exercise.

## Reading the field

![Track view during a branch with the local ground and wind probe](evidence/berlin-track.png)

- **Track** draws short streamlines on a horizontal slice through the aircraft at its current model altitude. The arrows point downwind. Cyan indicates upward air faster than 0.18 m/s, amber indicates downward air faster than 0.18 m/s and white covers the interval between. The animation uses simulation time. Pause or seek and the flow follows the recording.
- **Hover over the map** for ground elevation, selected roof height above that ground, horizontal field speed and vertical air velocity at the aircraft's altitude. The map shows the spatial field alone. The aircraft readout includes any additional random gusts enabled in the inspector. The readout shows the last integrated wind. The map samples the new endpoint.
- **1 km ahead** samples every 5 m along the instantaneous horizontal velocity direction. Cyan shows ground and amber shows roofs. The vertical plot covers 20–100 m of model elevation and clips taller features. The numeric gap uses the full sampled heights. It assumes constant altitude and a straight path. It can miss narrow features, and it cannot predict where the plane will fly.
- **AGL** measures height over bare ground. **LOW CLR** pauses a live flight at the first tick with less than 1 m of vertical separation between the aircraft reference point and the highest modeled surface beneath it. Rewind to an earlier tick to take control. The check cannot detect individual wing, wheel or wall contacts.

## What changes the aircraft

The [environment sampler](../world/environment.cpp) uses one local east/north frame for the map, the ground grid and the building mesh. A GL indexed mesh and the CPU use the same diagonal across each 8 m cell. The [Berlin DGM1 source](../assets/README.md) provides 591,361 grid heights spanning 28.90 to 73.11 m. The outer 128 m blend into the flat 50 m field at ±3,072 m. Some selected buildings extend beyond that square, with flat bases there. The ground values enter the local JSBSim elevation scale directly. This ignores differences between the survey and simulation vertical reference systems. The numbers are unsuitable for navigation.

The original aircraft starts at 350 m model altitude. The sample under the origin is 47.81 m, giving about 302.19 m clearance. Enabling terrain moves the surface without teleporting the aircraft. JSBSim receives the current local elevation for each integration. ALBATROSS updates it at the endpoint before measuring AGL. The underlying ground callback remains locally level. No sloped contact or landing forces are modeled.

Buildings use the existing simplified LoD1 roof triangles. Each vertex receives the local ground offset. A spatial index finds the highest covering roof by barycentric interpolation. The footprint can include multiple solids and courtyard holes. Geometry can disagree with the photograph. Survey coverage, map registration and mesh simplification all limit fidelity.

**Wind field** is a repeatable synthetic westerly. The baseline horizontal flow at 100 m is 5.2 m/s east and 1.4 m/s north before disturbances. A logarithmic height factor, three moving waves and a seed-dependent phase create spatially coherent variations. With terrain active, a 32 m canopy grid estimates roof cover using 16 probes per cell. Upwind cover suppresses near-ground speed and increases variability. Changes of terrain and canopy height along the flow drive a vertical component that decays with altitude. These effects are illustrative. No meteorological observations, calibrated turbulence spectrum or fluid solver are involved.

The world samples at the start of each 5 ms interval, adds the optional gust process and supplies one north/east/down velocity to JSBSim. Turning a switch on can introduce a wind step. Both wings see the same velocity. No wind controller, flight-computer payload or automatic steering was added.

## Reproduction and evidence

```bash
./fly --record-berlin runs/field-test.alb
./fly --check runs/field-test.alb
./fly --replay runs/field-test.alb
ctest --test-dir build/native --output-on-failure
ctest --test-dir build/core --output-on-failure
```

Choose a fresh output name. The recipe uses fixed manual inputs, including the same two short roll requests as the original demo. The saved 12,000-tick flight in `runs/berlin.alb` replayed exactly on the native and headless builds. Component checks cover the field centre, a terminal roof, spatial and temporal continuity, independent gusts, restoration of flat terrain, branching and the low-clearance stop. The SDL harness toggles both world switches and verifies the saved branch. The [Chase capture](evidence/berlin-chase.png) is from the Berlin demo. The Track image above is a separate branch of the frozen-probe exercise.

### Board regression

A separate experiment used the beginning of that same pilot tape with the standard diagnostics. Only clock boundaries crossed the board link. The board did not fly the aircraft. The [comparison](evidence/berlin-direct.json) covers all twelve cold boots, including loaded repeats and four additional controls. The compute fixture used eight steps (40 ms). Polling and sleep used four (20 ms). The 25 µs interrupt microscope retains 25,000 one-nanosecond holds without JSBSim. Recheck both retained batches with the following command.

```bash
python3 tools/accelerate.py --reference runs/berlin-ref --verify runs/berlin-direct
```

To regenerate on another machine after the [two emulator builds](direct.md#reproduce), run `python3 tools/lockstep.py --output runs/berlin-ref --steps 8 --tape runs/field-test.alb`, then `python3 tools/accelerate.py --reference runs/berlin-ref --output runs/berlin-direct`. Use fresh directories. The longer [one-second study](direct.md) remains the reference for sustained compute timing.

The direct driver's trace writer now formats each hot-path line into a bounded buffer before a single stream write. In [three timed pairs](evidence/trace-format.json) with the Berlin tape, polling took a median 750 ms versus 827 ms previously. Sleep took 339 ms versus 320 ms. The two sets of three sleep timings overlap. No general speed guarantee follows. For both drivers the recorded bus data, transfer clock, IRQ records, UART and boundary messages matched the retained SystemC fixture, and all four world frames matched the Berlin prefix. Raw paired runs and both host modules are retained under `build/atmos/board`.

The [separate Level 0 regression](evidence/level0-after-berlin.json) completed both 12,000-exchange runs with the original trace, including the loaded second run. All board-speed targets remain informational.
