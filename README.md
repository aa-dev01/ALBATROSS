# ALBATROSS

[Remaining work](TODO.md) · [Progress](docs/PROGRESS.md) · [Roadmap](docs/ROADMAP.md)

**[Tern A1 · Round 5 design study](docs/tern.md)**

![Tern A1 high-wing electric UAV](docs/evidence/Tern-A1.jpg)

Open [the interactive study](docs/evidence/tern.html) locally. Choose **Motor cut** and **0 W · 1.24 s**. The simulated propeller still turns at 5,196 rpm. Compare all four inputs with neutral flight. The study is a separate open-loop bench.

## The last microsecond · Round 7

Open [the timing experiment](docs/evidence/last-microsecond.html) locally and press **+1 µs**. Ideal energy rises by 0.00027 J. The 200 Hz model adds 1.35 J. [Follow the timeout](docs/interlock-audit.md) from the last valid pulse to a 1 µs numerical reference. The receiver now enforces expiry even when a caller resumes directly with an edge. Physical flight remains on hold.

## Flight dynamics audit · Round 6

**Keep Tern grounded.** Open [the interactive audit](docs/evidence/flight-audit.html) locally. Set shaft input to 270 W. JSBSim predicts a speed increase. An interpolation of independent wind-tunnel measurements predicts a decrease. [Review the data and physical unknowns](docs/flight-audit.md) before relying on the model.

Compare `./fly tern-front` with `./fly tern-front-control` at 4.465 s. The same pilot commands produce a 4.019° bank difference after fixing the wing gradient switch. In `./fly tern-timeout`, **PROP LIMIT** marks the first use of a propeller table endpoint beyond its data.

## First Breath · Round 5

Open [the standalone replay](docs/evidence/first-breath.html) locally or run `./fly first-breath`. Tern A1 crosses the westbound heading limit at 4.030 s. Step back 5 ms to see the last sample inside. The [approved Level 1 scorer](docs/first-breath.md#watch-the-first-crossing) reviews the full minute and identifies this as an ineligible pilot recording. Qualification awaits Abdullah’s aircraft code.

Compare `./fly tern-timeout` and `./fly tern-reenable`. Both lose two right aileron pulses and cut power. Only one receives [a fresh enable](docs/rig.md#motor-interlock).

## Fly Tern A1

Run `./fly tern-loss` and press **T**. The ailerons have different travel at acquisition 206. Read the captured SPI word and AXI completion above the left wing. Try `./fly tern-demo` as a control or `./fly tern` for manual flight. See the [deck guide](docs/tern-deck.md) and [approved simulation contract](docs/first-breath.md).

![Tern A1 over Tempelhof](docs/evidence/tern-deck.png)

## Two failures, one flight

Open [the combined replay](docs/evidence/rig.html) locally. Restore the right aileron pulse and watch gyro X change sign. Release the pitot clock and watch the compass return. The [integrated bench](docs/rig.md) traces both events through one ten-second recording.

## The silent shaft

Open [the shaft replay](docs/evidence/shaft.html) locally. Clear the omission to watch the apparent speed jump from 2,590 to 5,165 rpm. Compare **Bench stop** and **Bench loss** for two different motions with identical input traces. The [pulse study](docs/shaft.md) explains the ambiguity.

## The last byte

Open [the GNSS replay](docs/evidence/gnss.html) locally at **Message 5**. All six measurements are in, but the checksum finishes 83.333 µs after the physics boundary. Try **Cut byte 24** and **Next fix**. The [serial study](docs/gnss.md) shows how old the last verified position becomes.

## Four instruments, one clock

Open [the shared I²C replay](docs/evidence/shared.html) locally at **read 11**. The compass finishes sending one vector while three sensors update together. Compare **read 15**, then try **Hold 10.7 ms**. The [four-device study](docs/shared.md) covers the pitot, barometer, compass and battery monitor.

## Watch a healthy barometer go silent

Open [The borrowed clock](docs/evidence/pressure.html) locally at **read 7**. The pitot is holding their shared I²C clock low. Try **Silent pitot** at the same instant, then select **Hold 10.7 ms** and advance one read. The [pressure study](docs/pressure.md) follows the two simulated devices through the stock Virtual ZedBoard controller.

## Move one aileron pulse by a microsecond

Open [One microsecond late](docs/evidence/harness.html) locally. Keep **+1 µs** selected and change **Start servo motion** to **At falling edge**. The gyro changes sign. Then try **Omit pulse**. The [wiring study](docs/harness.md) explains the timing effect. The **I²C timing** tab shows why the stock controller can time out on its first address.

## Watch the gyro miss a reversal

Open [One sample behind](docs/evidence/stream.html) locally at **Read 207**. One missed conversion leaves the gyro reporting left roll while the fresh sample shows right roll. Step forward once to see them agree again. The [ten-second experiment](docs/imu-stream.md) checks 2,000 reads as Tern and the SPI controller advance together.

## Follow an IMU conversion through the SPI controller

Open [the IMU replay](docs/evidence/imu.html) locally. Start on **Across update**. The first six bits of byte 4 arrive before the update and the last two after it. Switch to **Read 2** to see the new pitch value. The [device guide](docs/imu.md) follows all six axes through the stock Virtual ZedBoard SPI model and its AXI-Lite responses.

## Catch a split gyro reading

Open [the offline avionics replay](docs/evidence/avionics.html) locally and press **Hold both bytes**. The roll rate changes without another flight. Switch to **25 MHz · lab trace** to reuse the byte timing captured during a stock Virtual ZedBoard boot. The [wiring proposal and experiment](docs/avionics.md) explain what is simulated and what the lab actually measured.

## Fly the Cub

Berlin Tempelhof, 300 m above the field. The engine is running. You have the controls.

```bash
# From the root of a native build checkout
./fly
```

Press **Space** to fly. Pull back with **↓**, push forward with **↑**, roll with **← →**, use **A D** for yaw and **W S** for throttle. Start with short taps. The aircraft is untrimmed. **Escape** pauses. For an outside view, press **C** and drag to orbit. Press **C** again to return to the deck.

**Fresh checkout or cloud task?** Start with [the setup and verification guide](docs/CLOUD.md). The [roadmap](docs/ROADMAP.md) covers the next engineering round, [architecture](docs/ARCHITECTURE.md) traces one world step, and [AGENTS.md](AGENTS.md) preserves Abdullah's decisions.

## Trace a blocked pitot tube

Run **`./fly iron`**. The latest pressure reading is 20 ms old. The pressure trapped in the tube is already 3.505 seconds old. Press **D** to clear the blockage, then **D** again to restore it. **G** takes you to the last tick the inlet was open.

![Iron Bird showing a negative differential pressure while the reference climbs](docs/evidence/iron-pitot.png)

Select one of eight instruments with **1–8**. **X** starts a five-second fault at the cursor. **E** exports all 24 signals and the schedule. Press **T** on the flight deck to inspect your own flight. The [Iron Bird guide](docs/iron.md) explains the models, the test cases and how to reproduce a custom schedule. Bench faults stay in replay.

## Find the aircraft by ear

Run **`./fly locate`**. Five microphones heard the motor cut out at different times. Press **Space** to trace the sound back across Tempelhof. The instrument estimates the position, altitude and time of the power cut from audio. **R** reveals the recorded flight.

![Five sound paths converging over Tempelhof](docs/evidence/backtrace-array.png)

Press **D** to delay one microphone by 20 ms. Look at the vertical error. **Z** zooms in, **W** changes the assumed wind and **J** jumps to the estimated event in Listening Post. Choose **Take control** to branch. The [Backtrace guide](docs/backtrace.md) includes the WAV-only command and five-seed experiment.

## Hear the aircraft go quiet

Run **`./fly listen`** with headphones. At 45.025 s the battery is already empty. The infield microphone still hears the motor. Press **Space** and listen for the high note to disappear while the propeller keeps turning.

![Listening Post tracking the Cub while the cutoff is still in transit](docs/evidence/listen-listening.png)

Try **Blind test** at 1× and press **Space** when you hear the change. Use **← →** to switch microphones, **J** to jump to the power cut and **K** to jump to its arrival. **L** opens the same instrument on your own recording. See the [listening guide](docs/listen.md) for the wind experiment, audio exports and model limits.

## The impossible photograph

Run **`./fly prism`**. One minute of pilot inputs is replayed with nine gust positions, six metres apart. The deck opens at the instant of widest separation. Each plane is at its own simulated position. Click a plane or a row and press **X** to isolate it. Choose **Fly selected** to take the controls in that world.

![Nine flights at the same instant over Tempelhof](docs/evidence/prism-peak.png)

Press **C** for the photograph, **G** to hide trails and **K** to return to the widest spread. **4** opens Prism on your own unshifted recording with a gust front. See the [experiment guide](docs/prism.md) for what changed, how to save a path and how to reproduce the measurements.

## Catch a gust on one wing

Run **`./fly ocean-demo`** and press **K**. The recording stops at 3.585 s, when the air sweeping up past the left wingtip is moving more than twice as fast in the aircraft's upward direction as at the right tip. The stick is centred. Step through the crossing with **,** and **.** or choose **Take control**.

![Nine stations across the Cub at the strongest wing gradient](docs/evidence/ocean-peak.png)

**I** toggles the 3D wind lines. Pull back with the mouse wheel to see the thermal columns. **3** opens the map with a probe you can move over the field. For a fresh manual flight run **`./fly ocean`**.

Then run **`./fly blackbox runs/ocean.alb`** and press **X**. The two flights have identical controls and weather settings. Only A uses the wind difference across the wing in the aerodynamic model. See [the experiment, controls and limitations](docs/ocean.md).

## Investigate a lying airspeed probe

Run **`./fly blackbox`**. At 13 s the packet is 40 ms old, but the measured value is three seconds old. Select **Packet** under *First difference* and zoom to **100 ms**. You can see exactly when the result diverged from a replay with the freeze removed.

![Airspeed sample history and comparison with the freeze removed](docs/evidence/blackbox.png)

Press **B** in any recorded flight to choose a switch to remove, then **Run B**. **X** shows both flights side by side. **Save B** preserves the alternate flight. The [investigation guide](docs/blackbox.md) covers the force arrows, energy ledger, exact tick entry and limits of the comparison.

## Fly into a storm on reserve

**`./fly tempest-demo`** opens a 60-second electric flight through a moving storm over Berlin. The storm includes lightning flashes. To suppress them, use `ALBATROSS_NO_FLASH=1 ./fly tempest-demo`.

Press **Space** and watch the power graph when the throttle opens at 8 s. The pack reaches its current limit. Press **K** to jump to the last fraction of charge at 44.725 s. Step forward with **.** and listen as you resume. The motor has stopped supplying power and the propeller is still turning.

![Current-limited electric Cub inside the storm](docs/evidence/tempest.png)

Start **`./fly tempest`** for manual flight on a full pack. **3** shows the moving cell. **P** swaps power and airspeed. **V** mutes the sound. The [Tempest guide](docs/tempest.md) explains how to branch the flight, export a movie, and interpret the experimental battery and weather models.

## Fly the Berlin wind field

Run **`./fly berlin`** for manual flight with surveyed terrain and moving air, or **`./fly berlin-demo`** to replay a minute with both enabled. Press **3** to see flow at aircraft altitude, then hover over the map to inspect a roof, the ground and the local wind. In Chase, compare the wind arrow with the heading ribbon. The arrow points where the air goes. The lower-right profile follows the current ground track for one kilometre at constant altitude.

**Berlin terrain** and **Wind field** are independent switches. The winds are synthetic. At less than 1 m clearance over sampled ground or a selected roof, manual flight pauses for review. The [field guide](docs/berlin.md) covers the physics, limits and board checks.

![Terrain and wind instruments in the native flight deck](docs/evidence/berlin-chase.png)

![Native flight bench showing the frozen probe 13 seconds into the demonstration](docs/evidence/flight-deck.png)

## Make one change

1. Press **O** and open **The frozen probe**, or launch `./fly demo`. Press **K** twice. At 00:10.005, tick 2,001, the freeze switch turns on. The eight-sample sensor delay means you're still seeing earlier measurements.
2. Press **Space**, then pause at 13 s or drag the timeline there. The amber line has stopped at 19.9 m/s. True airspeed has reached 27.5 m/s. Fresh packets are still arriving. Hover over the graph to read a sample. Click to seek.
3. Scrub back to 8 s. Click **Take control**. Press **Space**, hold **→** for about one second and release. Watch a violet aircraft peel away from yours. It follows the original flight at the same tick. The new flight inherits the switch positions and throttle at the fork. Future recorded inputs stay with the original.
4. Press **3** to compare paths, or try **Frozen airspeed** and **Packet loss** separately. A stopped value can look healthy. Missing packets leave gaps. **F5** saves a new recording into `runs/`. Check it with `./fly --check runs/<name>.alb` or open it again from **Flights**.

![The two aircraft separating after a different stick input](docs/evidence/ghost.png)

## Flight deck

| Action | Controls |
|---|---|
| Chase, Attitude, Track | **1**, **2**, **3**. **M** toggles the map. |
| Orbit, zoom, reset | Drag in Chase, scroll in Chase or Track, **R** to reset. |
| Change the framing | **F** expands the current view with instruments. **C** hides the deck in Chase. **F11** toggles fullscreen. |
| Inspect a failure | **J** and **K** jump between switch changes and battery depletion during replay. Hover over an amber timeline mark for details. |
| Compare a branch | **G** shows or hides the original 3D aircraft. The graph and map retain both histories. |
| Review and save | **O** opens Flights. **F5** saves a copy. **H** opens the keyboard guide. |

**Comma / period** move back or forward by one 5 ms tick. Rewinding enters read-only playback. **Take control** reconstructs the exact prefix and unlocks manual input. **Tab** pauses and enables keyboard navigation, **Enter** activates a focused control, **Esc** returns to flight keys. New flight, opening a recording, branching and exit automatically save unsaved flight data.

The manual bench uses JSBSim's piston J3 Cub as a surrogate. The default field stays flat for the original exercise. [Berlin terrain](assets/README.md) adds elevation and roof checks. Landing, full aircraft collision and damage are outside this release. The Virtual ZedBoard runs in the separate automated experiment below.

## Level 0 passed for the blocking echo

Both fresh processes completed **12,000 ordered returns each** and produced byte-identical simulation traces. The second ran with eight local arithmetic workers. Timing is informational under Abdullah's revised acceptance criteria.

| Final run | Simulated | Wall | Speed | p99 step | Host busy |
|---|---:|---:|---:|---:|---:|
| Baseline | 60 s | 0.769 s | 78.03× | 0.149 ms | 8.0% |
| Loaded | 60 s | 1.194 s | 50.27× | 0.266 ms | 61.0% |

**The real constraint is the clock.** The echo skips identical FPGA edges during a blocked ARM read. QEMU's normalized clock ended at 60.052 µs. A separate 20-step measurement with continuous FPGA clocking achieved just 0.0197× board time. Neither measurement establishes a flight-computer deadline. [Experiment, evidence and limits](docs/level0.md) · [ARM instruction rates](docs/cpu.md)

## Inspect an interrupt

Run `python3 tools/clock_diff.py` from the repository root to [compare two archived boots](docs/clock.md#compare-saved-captures). Both print PASS. After acknowledgement 61, one CPU receives an interrupt while the other sends another synchronization request. Read **#23** returns `0x201` versus `0x265`. Exit status 1 reports the observed difference. This check needs only Python.

Open the [interactive clock study](docs/evidence/clock-replay.html) offline. Compare **Aligned** with **+1 ns** and inspect read **#23**. The first counter value agrees even though the interrupted ARM instruction has changed. Check **Polling** to see a later value diverge.

The [paired clock experiment](docs/clock.md) repeated 520 IRQ boots at 13 synchronization intervals. Each interval reproduced its own trace under load. Only three reproduced the 1 ns reference. The continuous FPGA and active ARM still took 283 ms for a 5 ms instruction loop and 2.28 s for 5 ms of register polling at baseline. The experiment uses a private host emulator and the lab's existing diagnostic firmware. It runs separately from the deck and the Level 0 echo.

## Replay a live clock experiment

Run `./fly lockstep` to open the [200-step recording](docs/evidence/lockstep.alb) in the flight deck. The board and the world waited for one another every 5 ms while the guest ran one billion instructions. JSBSim used recorded pilot commands. The diagnostic ARM program only participated in timing.

Open the [AXI scope](docs/evidence/lockstep.html) and select **5 ms windows**. At 10 ms a read was halfway through the bus. The same read finished 10 ns after release. The [experiment and reproduction guide](docs/lockstep.md) covers the uninterrupted comparison, host load, per-channel evidence and current performance limits.

## Compare the accelerated board

The [direct RTL driver](docs/direct.md) ran the stepped compute loop **15.53× faster** and register polling **10.86× faster** than the retained SystemC reference. All 12 cases matched, including the loaded repeats. One simulated second of the reset-only loop still took 3.20 s and p99 between world releases was 25.57 ms. The original board path remains the default.

Open the [timing comparison](docs/evidence/direct.html) to inspect individual steps. The [reproduction guide](docs/direct.md#reproduce) includes both build paths and offline verification.

The [rootless cloud run](docs/direct.md#cloud-reproduction) repeated the 12 comparisons with a shorter compute loop. Open [Inside the hold](docs/evidence/poll-scope.html) at **10 ms**. Move ten nanoseconds to the right to see read **333,323** return. Compare [three scheduling paths](docs/polling.md) at the same recorded frame.

## Build

### Standalone world

On Linux with CMake 3.28+, Ninja, a C++20 toolchain and Python 3.10+, run `./tools/cloud-setup.sh`. This builds the headless simulator in `build/cloud` and checks it against the reference recordings. Repeat offline with `./tools/cloud-test.sh`. See [Cloud](docs/CLOUD.md) for automatic package setup, troubleshooting and verification scope.

### Native flight deck and board

The desktop and live diagnostics need additional dependencies. Use a C++20 library with `std::format` and the [pinned lab](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/tree/141b98a1194f454abf54e057d19d16ea11561d5f) at `../Virtual_ZedBoard_Lab`. Follow that revision's bootstrap instructions for the full lab, including ARM, Linux, VHDL and SDL3 dependencies. The build script checks the lab revision and tracked source. It writes the full build into ALBATROSS.

The desktop requires OpenGL 3.3 core and development headers plus an audio-enabled system SDL3 runtime. The lab supplies SDL3 headers but disables audio in its own library. Set `ALBATROSS_SDL_RUNTIME` at configure time to select a specific shared library. Display tests use SDL3's offscreen driver with a GL context and dummy audio. CMake caches hash-checked JSBSim and stb_image sources under `.deps/`. The scene loads the local assets and GLSL from the source checkout. Reconfigure and rebuild if you move it. Inter Medium, Inter SemiBold and Source Code Pro Medium are optional.

```bash
./tools/build-lab.sh
cmake -S . -B build/native -G Ninja -DCMAKE_BUILD_TYPE=Release -DALBATROSS_BOARD=ON
cmake --build build/native -j4
ctest --test-dir build/native --output-on-failure
./fly
```

Run the paired test explicitly. It creates a new directory and uses half the available logical CPUs for background load on the second pass. Keep the computer on power for comparable numbers. No artificial load is applied by ordinary CTest runs.

```bash
python3 tools/level0.py --output "runs/truth-$(date +%s)"
```

For the isolated world on a machine without the lab, configure a separate build with `-DALBATROSS_DISPLAY=OFF -DALBATROSS_BOARD=OFF`. Run its `albatross --record FILE [SEED]` and `albatross --check FILE` directly. Use a fresh filename for every recording.

## Read next

- [The vision, architecture, risks and twelve experiments](docs/vision.md)
- [The bench, switches, recording and ownership boundary](docs/bench.md) · [Dynamics and limitations](dynamics/README.md)
- [Level 0 protocol](docs/level0.md) · [Stock lab path](docs/board-investigation.md) · [Original discrepancy](docs/lab-observations.md) · [Clock investigation and reproduction](docs/clock.md)
- [Progress and handoff](docs/PROGRESS.md) · [Original brief](ALBATROSS_PROMPT.md)

The aircraft interface is open. Abdullah owns flight C and VHDL. The authorized Level 0 number echo is the only new guest program or hardware logic. The optional QEMU patches run on the host. No flight controller, automatic trim, navigation or stabilization is present.
