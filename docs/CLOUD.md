# Take ALBATROSS to Codex Cloud

**Goal** — a fresh session can build the world, reproduce the laptop evidence and start a useful investigation while the laptop sleeps. Read [AGENTS.md](../AGENTS.md) first. Keep [the roadmap](ROADMAP.md), [architecture](ARCHITECTURE.md) and [latest checkpoint](PROGRESS.md) close.

## One-time environment setup

After the owner publishes the project privately, connect only the ALBATROSS repository for the first environment. In Codex choose **Work in → Cloud → Create environment**. Use the repository root as the working directory. Follow the [official environment guide](https://learn.chatgpt.com/docs/environments/cloud-environments) for the current setup and publishing controls.

The reference environment is x86-64 Ubuntu 24.04 with GCC 13, CMake 3.28+, Ninja, Python 3.10+, Bash and GNU core utilities. No GPU, display server, lab checkout, GitHub token in the script or existing recordings are required. The initial fetch uses HTTPS to `codeload.github.com`. An OS package install also needs access to the configured Ubuntu mirrors.

**Install script for a disposable Ubuntu VM** with root or passwordless sudo and package network access

```bash
./tools/cloud-setup.sh --install
```

**When the tools are already installed**, including on the development laptop, use the unprivileged version

```bash
./tools/cloud-setup.sh
```

Both versions fetch the [pinned JSBSim archive](../dynamics/jsbsim.cmake) once, validate SHA-256, configure a Release build in `build/cloud` and run the complete portable suite. Two compile jobs are the default. Set `ALBATROSS_JOBS=1` for memory pressure. No long-running start service is needed. Publish the tested environment so new tasks can reuse the prepared files. If the hosted workspace lacks the cache, run setup again with access to the dependency.

**Repeat after edits**, with network disabled if desired

```bash
./tools/cloud-test.sh
```

The test script verifies `.deps/jsbsim/source.tar.gz`, the four [asset hashes](../assets/SHA256SUMS), CMake settings and test results. A fresh build directory works offline with just the archive. Keep `build/`, `.deps/` and `runs/` out of Git. Build trees contain absolute paths. After moving a checkout, start a new build tree and leave any useful evidence intact.

## First cloud message

Paste this into the first task once the repository and environment exist.

> You are joining ALBATROSS at Tempelhof. Read AGENTS.md, the original project brief, docs/ROADMAP.md, docs/ARCHITECTURE.md and the latest checkpoint in docs/PROGRESS.md. Work solo. First prove this workspace. Run ./tools/cloud-test.sh, or ./tools/cloud-setup.sh if the verified dependency is missing and network access is available. Report the Git revision, toolchain, test results and five reference comparisons. Explain how a 20 ms packet can carry a 3.505 s pressure history. Find the first change in simulated event order between the archived early-irq and late-irq QEMU logs, ignoring host socket names. Show the downstream difference on bus read 23. Separate observation from inference. Tell me which tests still require the laptop. Stop after the readiness report. No code changes, new gates or publication.

This deliberately small task tests whether the session can use the project and read the evidence. Once verified, assign the [first Round 4 deliverable](ROADMAP.md#first-cloud-task-after-checkout-verification) in a separate request. A new task has its own workspace. Save decisions in the repository and use the same cloud task for uncommitted follow-ups. Never count on local T3 settings, automatic quota recovery or a sleeping laptop being reachable.

## What a successful portable run covers

| Check | Expected evidence |
|---|---|
| Inputs | Pinned JSBSim SHA-256 and all four assets pass. The clock archive manifest checks 12 historical files. |
| CTest | `world.components`, `world.tapes`, [`dynamics.tern`](tern.md), [`dynamics.avionics`](avionics.md), [`dynamics.harness`](harness.md), [`imu.pins` and `imu.replay`](imu.md), [`imu.stream`](imu-stream.md) and [`pressure.pins` and `pressure.replay`](pressure.md) pass. Pressure tests cover two open-drain devices and four archived bus conditions. [`shared.replay`](shared.md) checks all four instruments against fresh flight samples. The stream check covers stepped flight, synthetic effects and recorded words. The harness checks pulse timing and the retained I²C traces. [`gnss.replay`](gnss.md) checks 12 generated serial traces. [`shaft.replay`](shaft.md) checks eight shaft traces, four with concurrent serial data. [`rig.replay`](rig.md) checks the combined flight against archived selections. The lab test `board.rig` runs all four branches. Live SPI, I²C, `board.gnss` and `board.shaft` tests require the lab. Avionics checks source timing, missing updates and two byte schedules. Tern checks geometry, five pairs of fresh processes, control signs and motor cut. The tape suite exercises corrupt recordings and board-window protocol errors without a live board. |
| Diagnostic contracts | [Archived clock mutations](../tests/clock_contract.py) are rejected. [Capture comparisons](../tests/clock_diff.py) locate changed events and flag missing evidence. [Scorer tests](../tests/gate.py) check the existing Level 0 rules. |
| Fresh processes | [Replay check](../tests/cloud_replay.py) generates Tempelhof, Berlin, Tempest and Ocean twice each at seed 26061948. Every same-build pair must match byte for byte. `--check` reintegrates each flight. |
| Instrument history | Two all-fault Tempest exports match. All 96,000 rows must be ordered. The blocked pitot is valid at tick 2,500 with sample 2,496 and origin 1,799. |
| Cross-build comparison | Five files match the [laptop hashes](evidence/cloud-reference.sha256) for the four 12,000-tick flights and Iron Bird CSV. The wrapper requires all five. |

The laptop hashes are a regression baseline from the Iron Bird release. This is separate from the approved flight-level rules. Cross-build identity is a measured property of specific toolchains. If the result changes, first distinguish a same-build mismatch from a difference with the original build. Keep the two outputs and identify the first changed row. Check compiler, CPU, math library, archive, assets, model version and intended physics changes. Preserve historical references. An intentional model revision deserves a named comparison with its old behavior.

For diagnosis retain the files in a **new** directory. Run the following in Bash from the root. The final comparison exits nonzero on any laptop difference.

```bash
case_dir=$(mktemp -d build/case.XXXXXXXX)
python3 tests/cloud_replay.py build/cloud/albatross --require-reference --output "$case_dir/results"
```

The files survive a failed comparison. To repeat only the experiment, use a fresh name.

```bash
case_dir=$(mktemp -d build/case.XXXXXXXX)
build/cloud/albatross --record-tempest "$case_dir/flight.alb"
build/cloud/albatross --check "$case_dir/flight.alb"
build/cloud/albatross --iron-csv "$case_dir/flight.alb" 255 > "$case_dir/iron.csv"
awk -F, '$1 == 2500 && $2 == "Pitot tube"' "$case_dir/iron.csv"
```

## From a cloud change to a flight

1. Give the task one scientific question, permitted files, evidence to retain and a stop condition. Keep a single owner per change. Review its diff and test output. [GitHub Actions](../.github/workflows/headless.yml) runs the portable setup on pull requests, pushes to main and manual dispatch once Actions is enabled.
2. Before crossing machines, make the approved work available on a branch. Keep secrets and large run archives local. Never assume a cloud VM has access to a local capture mentioned in a historical report.
3. On the laptop review the diff before executing it. Follow the [native build](../README.md#native-flight-deck-and-board), then run the native tests. Check for skipped live cases. Rebuild the [private host emulators](direct.md#reproduce) for clock changes. The stock lab, active board performance, actual SDL input, OpenGL appearance, audio and final timing runs need separate verification.
4. For a live regression use `python3 tools/level0.py --output "runs/truth-$(date +%s)"` on a prepared laptop with a fresh destination. The second run applies CPU load. A portable green check cannot promise live timing or flight readiness.
5. Record the question, implementation, observations, limits, exact reproduction commands and next step in [PROGRESS.md](PROGRESS.md). Hand off at a reproducible boundary. Publish or merge only with Abdullah's authorization.

## Optional rootless Tern display

The prepared Debian worker had local GL headers under `$ZH` after sourcing `.deps/zed-host/activate`. The pinned lab builds SDL without sound. Reuse its source and build a separate audio-enabled library in this repository. These commands are specific to this worker. The portable checkout has no SDL dependency.

```sh
source .deps/zed-host/activate
cmake -S ../Virtual_ZedBoard_Lab/.deps/src/sdl3-7f3ae3d57459e59943a4ecfefc8f6277ec6bf540 \
  -B build/deck-sdl -G Ninja -DCMAKE_BUILD_TYPE=Release -DSDL_AUDIO=ON -DSDL_OFFSCREEN=ON \
  -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_SHARED=ON -DSDL_STATIC=OFF \
  -DSDL_UNIX_CONSOLE_BUILD=ON -DSDL_DUMMYAUDIO=ON
cmake --build build/deck-sdl -j2 --target SDL3-shared
cmake -S . -B build/native -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DALBATROSS_DISPLAY=ON -DALBATROSS_SDL_RUNTIME="$PWD/build/deck-sdl/libSDL3.so" \
  -DOPENGL_gl_LIBRARY=/usr/lib/x86_64-linux-gnu/libGL.so.1 -DOPENGL_INCLUDE_DIR="$ZH/include" \
  -DOpenGL_GL_PREFERENCE=LEGACY -DALBATROSS_DECK_TEST_TIMEOUT=180
cmake --build build/native -j2
LP_NUM_THREADS=3 ctest --test-dir build/native --no-tests=error --output-on-failure
```

[The deck checks](tern-deck.md) use software rendering and dummy audio. The optional timeout gives each offscreen deck test 180 wall seconds here. The default 35 s can expire during software rendering. This setting leaves the simulation clock, assertions and board deadlines unchanged. Keep the build directory idle during CTest. Real display, audio device and input latency require a separate check.

## If setup fails

- **Missing or corrupt archive** — inspect the pin and network policy. Quarantine a mismatched archive outside the checkout. Run setup again. Never bypass TLS or checksum verification.
- **No apt access** — choose a prepared toolchain or have the environment install the dependencies. Use the script without `--install` once they are available.
- **Missing lab, SDL or OpenGL** — verify the build directory and flags. `./fly` targets `build/native`. Use `build/cloud/albatross` for the standalone world.
- **Interrupted run** — check active processes and retained files first. Resume a build with the test script. Use new recording paths. There is no cross-process board snapshot.
- **Publication checklist** — see [the repository audit](REPOSITORY.md) for private context, licensing and dependency boundaries.
