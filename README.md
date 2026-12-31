# ALBATROSS

**A flight simulator you can rewind, change and fly again.** Built in C++20 with JSBSim, a native OpenGL flight deck and a separate Virtual ZedBoard lab.

[Try the replay](#try-the-replay) · [Read the code](#read-the-code) · [Build](#build) · [All experiments](docs/GALLERY.md)

[![Nine simulated J3 Cub trajectories in one native flight deck view over Berlin Tempelhof](docs/evidence/prism-clean.png)](docs/prism.md)

**One pilot. Nine flights.** Each aircraft follows the same minute of recorded stick inputs over Berlin. Between runs, the gust front moves six metres. At 53.765 seconds, the two farthest aircraft are **89.154 m apart**.

## Try the replay

Download [**Prism**](docs/evidence/prism.html) with GitHub’s **Download raw file** button and open it in a browser. The single file works offline. On the [native deck](#native-flight-deck-and-board), run `./fly prism`.

1. Choose **First 1 m**. The +24 m flight has just pulled a metre away from the reference.
2. Press **Play**, then **Peak spread**. The −12 m and +24 m paths are now farthest apart.
3. Pick **+12 m**. It is only **1.322 m** from the reference. Why did shifting the front half as far produce such a different result? [Inspect the wind field and the nine integrations](docs/prism.md#what-changes-in-each-integration).

The viewer replays recorded positions. The native deck also lets you take the controls at any tick and fly alongside your original future.

## A missing pulse changes the sign of a gyro reading

[![Tern A1 with separate aileron travel and a captured SPI word on the native deck](docs/evidence/tern-deck.png)](docs/tern-deck.md)

On [Tern A1](docs/tern.md), the left and right ailerons have independent actuators. Remove one pulse on the right. At 1.030 s the two simulated gyro readings have opposite signs.

| At acquisition 206 | Right travel | Gyro X | SPI bytes |
|---|---:|---:|---|
| Both pulses arrive | 1.620° | +0.06250°/s | `00 04` |
| Right pulse missing | 0.540° | −0.65625°/s | `FF D6` |

[Open the four recorded trials](docs/evidence/rig.html) locally and restore the pulse. Or run `./fly tern-loss` and press **T**. The [signal trace](docs/rig.md) follows the low byte across the virtual board bus at 1.035002290 s.

## Read the code

| Question | Start here | Check the result |
|---|---|---|
| How does one input become motion in 5 ms? | [World step](world/world.cpp) → [JSBSim adapter](dynamics/dynamics.cpp) | [World tests](world/checks.cpp) |
| How can you take over an old flight? | [Reconstruct the prefix](world/session.cpp) → [verify the tape](world/recording.cpp) | [Corrupt a recording](tests/recordings.py) |
| Where did 89.154 m come from? | [Shift one weather field](world/ocean.cpp) → [compare each pair](world/prism.cpp) | [Independent distance check](tools/prism.py) |
| Can a pulse beat a timeout at the exact same instant? | [Simulated receiver](dynamics/include/albatross/tern_outputs.hpp) | [30,090 boundary cases](tests/outputs.cpp) · [Step one microsecond](docs/evidence/last-microsecond.html) |
| Can five microphones locate a power cut? | [Acoustic model](world/acoustics.cpp) → [position solver](world/locator.cpp) | [Delay one microphone by 20 ms](docs/backtrace.md#make-the-map-lie) |

ALBATROSS runs manual and recorded flights. The board experiments test simulated devices, bus traffic and clock synchronization. The [diagnostic echo](docs/level0.md) passed two 12,000-exchange runs. Connecting an aircraft controller is still ahead. The [architecture](docs/ARCHITECTURE.md) shows how the simulator keeps private flight data out of the aircraft interface.

## Build

### Standalone world

On Linux with CMake 3.28+, Ninja, C++20 and Python 3.10+, run from the project root. The first build fetches pinned dependencies. No display or board checkout is needed.

```bash
./tools/cloud-setup.sh
python3 tools/prism.py
```

The second command regenerates nine flights, checks **432,000 pairwise distances** and compares the viewer with the checked-in file. Repeat the portable suite offline with `./tools/cloud-test.sh`. See [setup and troubleshooting](docs/CLOUD.md).

### Native flight deck and board

The desktop and live diagnostics need additional dependencies. Use a C++20 library with `std::format` and the [pinned lab](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/tree/141b98a1194f454abf54e057d19d16ea11561d5f) at `../Virtual_ZedBoard_Lab`. Follow that revision's bootstrap instructions for the full lab, including ARM, Linux, VHDL and SDL3 dependencies. The build script checks the lab revision and tracked source. It writes the full build into ALBATROSS.

The desktop requires OpenGL 3.3 core and development headers plus an audio-enabled system SDL3 runtime. The lab supplies SDL3 headers but disables audio in its own library. Set `ALBATROSS_SDL_RUNTIME` at configure time to select a specific shared library. Display tests use SDL3's offscreen driver with a GL context and dummy audio. CMake caches hash-checked JSBSim and stb_image sources under `.deps/`. The scene loads the local assets and GLSL from the source checkout. Reconfigure and rebuild if you move it. Inter Medium, Inter SemiBold and Source Code Pro Medium are optional.

```bash
./tools/build-lab.sh
cmake -S . -B build/native -G Ninja -DCMAKE_BUILD_TYPE=Release -DALBATROSS_BOARD=ON
cmake --build build/native -j2
ctest --test-dir build/native --output-on-failure
./fly prism
```

Run `./fly tern` for manual flight. Use **Space** to start, arrow keys for pitch and roll, **W/S** for throttle and **Esc** to pause. [Controls and experiments](docs/GALLERY.md#flight-deck) · [Run the paired echo](docs/level0.md)

## Project notes

[Roadmap](docs/ROADMAP.md) · [Progress](docs/PROGRESS.md) · [Remaining work](TODO.md) · [Simulation limits](docs/flight-audit.md) · [Assets and provenance](docs/REPOSITORY.md)
