# ALBATROSS handoff · 1 January 2027

**Round 18 compared [both shaft timing options](shaft-phase.md). Next integration step is the reader-only review. TernPack and live integration remain on hold.** Resume from the [checklist by owner](../TODO.md). See the [latest checkpoint](#round-18--a-pulse-in-transit). Read [AGENTS.md](../AGENTS.md), the [roadmap](ROADMAP.md) and the [architecture](ARCHITECTURE.md). On a new machine start with [Cloud](CLOUD.md). The native rig uses `./fly` and `./fly demo` from the repository root. The sibling lab stays separate. Raw paths under `runs/` are local to the host. A new clone has only the curated evidence.

## Decisions to preserve

- Abdullah writes flight C and VHDL. Only the test-only echo in `board/level0/` is authorized. No aircraft-side code, invented autopilot, compensation, trim or control laws. Preserve the [approved logical connections](harness.md#agreed-wiring-direction). Preserve the [approved simulation interface and startup and loss rules](first-breath.md).
- Maximum **one** subagent. The recovery work was completed in the main session. No background report is pending.
- Level 0 correctness is mandatory. Performance remains a target. Run the second trial under load. Level 1 has approved criteria. Levels 2–5 remain open. Propose the numbers for each and obtain agreement before implementing its verdict.
- The old polling cutoff and unpaced transport experiment are historical. The current [protocol](level0.md) and [scorer](../tools/level0.py) supersede them. Preserve old evidence.

## Verified locally

1. Built the full pinned lab at `build/zedboard` from source. Seven selected [upstream checks](lab-observations.md) passed. Found an unresolved guest-visible IRQ timestamp split. The lab's tracked source is unchanged.
2. Recovered all nine completed [CPU samples](evidence/cpu.json) after the interruption. The methodology and interpretation are in [cpu.md](cpu.md).
3. Built native C++20 with JSBSim, SDL3, Dear ImGui, the lab ARM libraries and a dedicated echo netlist. Five local checks passed, covering clock equivalence, scorer failure cases, mechanics and branch reconstruction, tape integrity and desktop input.
4. The final paired experiment at `runs/level0/` passed. Two fresh traces matched exactly including 24,000 total exchanges. Load rose from 8% to 61% busy. See [final report](evidence/level0.json). Earlier development pairs at `runs/echo-headless/` and `runs/level0-native/` produced the same simulation trace. The final binary checks the actual word inside the world process.
5. Measured the [continuous clock reference](evidence/clock-profile.json). Keep its 0.0197× board speed visible alongside the faster idle-skipping results. The blocked ARM clock took only 60,052 ns to reach disconnect. No flight budget follows.
6. Verified `./fly demo`, an exact 12,000-row replay, and a native [desktop capture](evidence/flight-deck.png). The original exercise uses an airborne piston J3 Cub over a flat field. The Berlin and Tempest variants below add terrain, weather and electric propulsion. A finished UAV, takeoff, landing and damage remain future work.
7. Built the isolated headless world in `build/core`. Both standalone tests passed and the headless executable verified the native recording. Independently checked the final four binary hashes, all 24,000 input words, read and write counts, return edges, tick frontiers, both p99 values and the three CPU medians against the retained evidence. No emulator or load worker was left running.

## Flight deck revision

The pilot can now move between flying and inspecting the same recording without leaving the app. The primary view gets the largest area. The six readouts, fault switches, input bars and timeline stay in place across Chase, Attitude and Track. The [manual start](evidence/manual-start.png) uses the space reserved for the airspeed graph to teach the controls until the first measurement arrives.

| Task | Earlier bench | Current deck |
|---|---|---|
| Fly over the field | Instrument view and plotted track | Orbit the original 3D Cub over [Berlin city data](../assets/README.md), inspect moving surfaces or hide the controls |
| Find the frozen probe | Scrub a 60 s timeline | Jump twice with **K** to tick 2,001, then step through the 40 ms sensor delay |
| Compare a branch | Two traces on a grid | Watch [both aircraft](evidence/ghost.png) at the same tick, then compare clearance, ground track and airspeed |
| Open another flight | Launch from the shell | Open **Flights**, select a recording and validate it before replacing the current flight |

### Verification after the redesign

- All five native and both standalone headless tests passed. A fresh 12,000-row demo was byte-identical to the earlier recording. Both builds replayed it exactly. The existing 5,467-row manual tape also verified on the native build.
- The [SDL test](../world/deck_checks.cpp) exercised 1080 × 675, 1440 × 900 and 1700 × 800 windows. It saved the exact freeze boundary and replayed the recordings from its private temporary directory. Frame comparisons tested the ghost, camera orbit and reset. Separately, a fixed-pose render with only one applied axis changed at a time showed that all three hinged surfaces move independently.
- The Dear ImGui scope checks passed for all three UI translation units. The UI skill's own structural and semantic tests and template compilations passed, including the pinned Dear ImGui headers. Runtime testing used the pinned lab version.
- A local offscreen Chase measurement on the RTX 5070 Laptop GPU took 0.57 ms median and 2.57 ms p99 over 600 frames after 50 warmup frames. The 1440 × 900 harness used four replay ticks per frame, no vsync and a GPU finish after each swap. This excludes desktop composition, live physics, capture, encoding and the board. It gives no guarantee of displayed frame rate or flight-computer timing.
- The [post-UI echo regression](evidence/level0-after-ui.json) completed both sets of 12,000 returns. The second used eight load workers. Both full traces matched the original `runs/level0/1/trace.txt` byte for byte. The original [release evidence](evidence/level0.json) still refers to the previous binary. No board, flight logic, protocol, physics or acceptance limit changed.

## Clock investigation · 27 December

The [clock study](clock.md) and [interactive trace inspector](evidence/clock-replay.html) cover the standalone Phase 1 experiment. The installed lab and the manual flight bench still use their original paths. The optional host patches live in `board/clock/`. Run `./tools/build-clock.sh` after the lab bootstrap, then build the native targets. The private binaries are cached in `build/clock-qemu/current/`. No upstream publication or later level gate was introduced.

- Captured the reversed instruction commit and idle jump, the early synchronization acknowledgment and a missing startup timer. The paired worker settles same-time signal updates before replying, accounts for AXI waits and starts one A9 from a verified pause. It rejects a transfer straddling a terminal deadline.
- The final experiment is in `runs/clock-study-phase1/`. The unpaused development sweep in `runs/clock-study/` failed correctly. Preserve both. The [summary](evidence/clock-study.json) covers 520 fixed-configuration IRQ boots, 12 continuous 5 ms samples and 60 original controls, with a separate calibration. Check it with `python3 tools/clock_study.py --verify runs/clock-study-phase1`. The two 3,990 ns gaps belong to this particular firmware. The adjacent 3,991 ns case exposes the first changed instruction even when the first counter value matches.
- A fresh short run in `runs/clock-smoke/` reproduced all 15 reference traces. Seven native tests and two headless tests passed, including the optional paired hardware test. Both 12,000-step traces in the [fresh echo run](evidence/level0-after-clock.json) matched the original release. The exposed hardware clock still falls well short of real time. See the [5 ms budgets](clock.md#five-milliseconds-of-useful-work).

## Resumable windows · 28 December

The [lockstep guide](lockstep.md) documents the running board and JSBSim handshake. `./fly lockstep` opens the 200-step recording. The [scope](evidence/lockstep.html) shows channel counts, the four polling boundaries and measured release times. This experiment uses recorded flight inputs and existing guest diagnostics. No aircraft-side interface was selected.

- All 12 captures completed before the interruption. The recovered logs and binary identities were checked before producing the [summary](evidence/lockstep.json). Recheck them with `python3 tools/lockstep.py --verify runs/lockstep-200`. Keep that directory intact.
- The 1 ns run caught all 152 reads and 32 writes between acceptance and response. The live world held transaction 333,323 over the 10 ms boundary. Full GP0 results, IRQ records, UART and simulated totals agreed with continuous execution. The compute fixture ran one billion instructions. Both 200-step recordings matched the source prefix. The stepped and loaded runs took 49.61 s and 92.59 s per simulated second.
- Eight native and two standalone tests passed. Both builds replayed all six saved segments. The [echo regression](evidence/level0-after-lockstep.json) matched the original 12,000-row trace in each run. The optional live test rejects stale releases and detects an earlier interrupt even if the guest self-test succeeds.

## Direct RTL timing experiment

- The [private driver](direct.md) has a separate emulator cache built with `./tools/build-clock.sh --direct`. The unmodified lab model runs inside the private QEMU. The original SystemC path remains the default. No guest firmware, VHDL or interface changes were needed.
- The [comparison](evidence/direct.html) covers 12 new cold boots against the retained 12 cases plus four controls. All observations required by the verifier matched. The one-billion-instruction loop went from 49.643 s to 3.196 s, or 6.257 s under load. The stepped and loaded p99s of 25.57 and 36.63 ms still exceed 5 ms. Polling took 830 ms for 20 ms of board time.
- Re-audit with `python3 tools/accelerate.py --reference runs/lockstep-200 --verify runs/direct-200`. Keep both captures. The [summary](evidence/direct.json) includes the callback profiles, full-edge control and separate wide-timer experiment. Only the reset-only control changed the timer schedule. Do not apply that change to interrupt workloads.
- All nine native and two standalone tests passed. The headless world replayed all six new recordings. The [fresh Level 0 regression](evidence/level0-after-direct.json) matched the original trace, including the loaded second run.

## Berlin field experiment

- Fly with `./fly berlin` or replay `./fly berlin-demo`. The [field guide](berlin.md) explains the 8 m DGM grid, roof checks, terrain profile, synthetic three-axis wind and Track probe. Flat mode and the original demo remain available. No aircraft-side code changed.
- Nine native and two standalone tests passed. The native and headless builds replayed all 12,000 new samples. The SDL harness saved a branch with both new switches. The measured CPU and GPU scene use the same grid and selected roof geometry. The single-point low-clearance stop does not model landing or impact.
- All [twelve direct cases](evidence/berlin-direct.json) and four controls passed with the new tape. Recheck `runs/berlin-ref` and `runs/berlin-direct` together. The bounded trace writer improved the polling median in a small paired study. The sleep median rose. The [Level 0 regression](evidence/level0-after-berlin.json) matched the original trace.

## Tempest · 28 December

- Run `./fly tempest` for full charge or `./fly tempest-demo` for the one-minute reserve recording. The [flight guide](tempest.md) covers lightning suppression, the storm, battery, stereo audio and video export. All new behavior belongs to the world and observer. No aircraft-side code or interface was added.
- The default tape reaches zero charge at tick 8,945 and zero motor power at 8,946. **K** finds the depletion event, **P** switches graphs and **V** mutes audio. The live deck links the system SDL3 runtime because the lab disables audio. The lab remains unchanged.
- Ten native and two standalone tests passed. Both builds replayed the flat, Berlin and Tempest recordings. Fresh recordings matched across builds for two storm seeds. The default 48 kHz WAV also matched exactly. The SDL disk driver captured nonzero live output and the default audio device opened. The local MP4 decoded successfully with 1,500 frames and 60 s of stereo audio.
- Both 12,000-step runs in the [Level 0 regression](evidence/level0-after-tempest.json) matched the original blocking echo trace byte for byte. Eight workers loaded the second run. The separate continuous clock findings still apply.

## Black box · 28 December

- Start with `./fly blackbox`, or press **B** during a recorded flight. The [investigation guide](blackbox.md) walks through a frozen probe and a repeat of Tempest without the storm. **X** splits the two views. The local movie `runs/blackbox-tempest.mp4` uses flight A audio and suppresses lightning flashes.
- The [trial runner](../world/investigation.cpp) changes one switch while preserving pilot commands. The first different packet in the frozen-probe comparison is at 10.045 s. Aircraft motion is identical. The [split capture](evidence/blackbox-split.png) shows a different result with storm removal. Derived force and probe history remain private to the observer.
- Twelve native tests and two standalone tests passed. Both builds replayed all three reference flights. The [blocking echo regression](evidence/level0-after-blackbox.json) matched the original trace in two fresh 12,000-step trials including an eight-worker loaded repeat. No new aircraft interface or level gate was introduced.

## The Invisible Ocean

- Start with `./fly ocean-demo` and **K**, or use `./fly ocean` for manual flight. The [experiment guide](ocean.md) includes the [nine-station view](evidence/ocean-wing.png), [map](evidence/ocean-track.png) and [comparison](evidence/ocean-split.png). The local `runs/ocean.mp4` passed a full decode with 1,500 frames and 60 s of stereo audio.
- Added three independent switches for thermals, gust front and aerodynamic coupling. The world samples a synthetic field over the model span. Both generated Cub variants can use a fitted rolling gust in their existing aerodynamic derivatives. This is a whole-aircraft approximation. Validation against measured airframe and weather data remains open.
- `./fly blackbox runs/ocean.alb` removes the gradient in B and preserves all recorded commands. At 10 s A banked −31.66° and B banked −16.53°. On this host, an independently generated 12,000-row Ocean tape matched the original byte for byte. Its SHA-256 is `766d1e4d9d970d5eeb267594b72724f0841e9188d9398d028283810f891dddeb`.
- All 13 native and both standalone checks passed. Both builds replayed all four demos exactly. UI checks passed. The [paired echo](evidence/level0-after-ocean.json) returned 12,000 correct exchanges on each run. Both traces matched the original Level 0 trace. The loaded run used eight workers. No board code or later level gate changed.

## Prism · The impossible photograph

- Launch `./fly prism` for the [nine-flight experiment](prism.md). **4** opens the same tool on unshifted recordings with a gust front. **X** isolates a flight, **K** finds the widest spread, **C** shows the [photograph](evidence/prism-clean.png) and **Fly selected** branches the selected history.
- Signed offsets from −24 to +24 m are persisted in the [recording header](bench.md). The reference remains unchanged. The longest pairwise distance was 89.154 m at tick 10,753 between −12 and +24 m. These are synthetic inputs. The trial does not estimate probabilities.
- Local exports are `runs/prism.mp4` (1,500 frames, 60 s, verified by full decode) and `runs/prism.csv` (108,000 samples, SHA-256 `64ba0db6dbbcde704fb493af024998f0e02f34f68f80ddb6c0503c5e64dbb8c3`). Native and standalone CSV files matched. An independent pass over all pairs verified the spread and reference distances from the exported coordinates.
- All 14 native and two standalone checks passed, including the saved offset takeover. Both builds replayed all four demos exactly. The Dear ImGui scope and quality checks passed. Both runs of the [echo regression](evidence/level0-after-prism.json) matched the original trace, with eight load workers on run two. No changes to the board or aircraft interface.

## Listening Post · One power cut, three arrival times

- Launch `./fly listen` for the [microphone experiment](listen.md). **L** opens it on any nonempty recording. The tracked views, moving wavefront, spectrogram and blind test run in the observer. Switching to still air preserves the recorded flight.
- The battery reaches zero at 44.725 s. The sound of the motor cutting out reaches Infield at 45.740 s, East at 47.712 s and West at 47.969 s. A short local headphone mix pairs Infield and West in `runs/listen-stereo.wav`. The [waveforms](evidence/listen-waves.png) show why the propeller remains audible.
- The native and standalone builds produced identical arrivals and all three microphone WAVs. The 60 s Infield movie passed full decode. A blind-test playback capture matched the first 100 ms of the corresponding WAV segment within PCM rounding. Both [Level 0 echo runs](evidence/level0-after-listen.json) matched the original 12,000-exchange trace. The second used eight load workers. The aircraft interface remains open.

## Backtrace · Find a power cut from five microphones

- Launch `./fly locate` or press **X** in Listening Post. The [guide](backtrace.md) covers reverse propagation, independent wind and clock errors, the [overhead reveal](evidence/backtrace-reveal.png) and the separate five-WAV solver. The local 16 s film `runs/backtrace.mp4` passed a full decode of 400 frames.
- [Five seeds](evidence/backtrace.json) produced identical reports on both builds. With synchronized clocks, position errors ranged from 0.004 to 0.680 m in this synthetic experiment. Moving the M2 samples 960 frames later pushed the errors to 11.23–14.89 m. The reference missed vertically by 11.817 m despite a 0.469 ms timing residual.
- All 16 native checks and both standalone checks passed. The locator test reveals the flight, changes model assumptions, jumps to the estimated tick and reconstructs the saved branch through tick 8,946. Both builds replayed all four demos exactly. The ImGui checks passed. Both [echo trials](evidence/level0-after-backtrace.json) matched the original trace, including the loaded run with eight workers. No board, flight logic, physics or level criteria changed.

## Iron Bird · Eight instruments on one replay

- Launch `./fly iron` or press **T** after a recorded tick. The [bench guide](iron.md) covers 24 components, eight independently scheduled fault windows, source tracing and CSV reproduction. **E** exports signals and timings. **F5** saves a flight copy. The rig uses provisional world-side models. No aircraft interface has been selected.
- At tick 2,500 the [pitot packet](evidence/iron-pitot.png) is 20 ms old. Its total line last updated 3,505 ms ago. **G** finds tick 1,799. A [GNSS outage](evidence/iron-gnss.png) instead marks the held fix invalid. The battery load alone moves zero motor power 305 ticks earlier in the rig without changing the flight.
- All 17 native and two standalone checks passed. Both builds replayed the four demos and produced byte-identical 96,000-row reports on Tempest with all eight windows enabled. The SDL rehearsal exported a custom schedule and verified takeover through tick 1,800. The ImGui checks passed. The local silent walkthrough `runs/iron.mp4` decoded all 1,200 frames. The full report is in `runs/iron.csv`.
- Both [post-bench Level 0 runs](evidence/level0-after-iron.json) matched the original trace for all 12,000 exchanges per run, including the second under eight load workers. The speed and p99 targets were met for the idle-skipping echo. Keep the [guest CPU study](cpu.md) and [continuous clock reference](clock.md) separate.

## Phase A · Portable checkout and cloud handoff

- Start with [the first cloud task](CLOUD.md#first-cloud-message). [AGENTS.md](../AGENTS.md) preserves the ownership boundary, working style and one-subagent ceiling. [The roadmap](ROADMAP.md) places Break the Clock after Iron Bird. The recommended first investigation uses only the archived clock streams.
- On the laptop, a clean Git-index export on Fedora 44 with GCC 16.2 and a separate Ubuntu 24.04 container with GCC 13.3, CMake 3.28.3, two CPUs and a 6 GiB limit reproduced the [five reference hashes](evidence/cloud-reference.sha256). The Ubuntu files also matched the four original recordings and the 96,000-row report by direct byte comparison. A second cold build worked offline from the verified archive in a path containing a space. The scripts reject absent or corrupted cache inputs during offline verification.
- Rebuilding the laptop targets preserved the native executable hash. All 17 native tests and both standalone tests passed. The portable scripts also check the historical clock files and the Level 0 scorer offline. No live Level 0 campaign was repeated for this packaging change.
- [Repository audit](REPOSITORY.md) documents the publication set and open licensing decisions. The GitHub workflow is prepared locally. No hosted Actions run, Codex Cloud VM, actual cloud board capability or overnight quota behavior has been verified. Private publication and account setup are subsequent phases.

## Round 4 · First divergence

- On the cloud checkout based on `5191f50`, run `python3 tools/clock_diff.py` for the [original IRQ pair](clock.md#compare-saved-captures). The first ten QEMU events agree through ACK 61. The next event is an IRQ receipt or SYNC 62. The bus agrees through the rising edge, then read 23 differs by 100 ticks. The comparison uses file order and records missing evidence. It leaves the captures unchanged.
- The pinned sibling at `141b98a` and both private emulator paths built without root. All eight launch profiles passed headless preflight and 22 selected lab tests passed. GCC 14.2 required a local `-O2` override on the lab's 3D bench `ui_vga.cpp` with warnings still fatal. On this host the tools are activated with `source .deps/zed-host/activate`. Local wrappers and build trees are outside Git. The earlier paired Level 0 validation completed 12,000 ordered returns twice with identical simulation traces, including two load workers on run two. Interactive graphics and audio remain unverified here.
- The live 3,990/3,991 ns comparison reproduced different interrupted PCs (`0x1002fc`, `0x100300`) with the same first returned tick, 459. The CPU issued read 23 at 4,966 or 4,967 ns. Both completed at 4,980 ns. Matching read values alone miss this difference.

## Round 4 · Cloud timing baseline

- The [ELF investigation](cpu.md#why-the-cloud-elf-initially-failed) isolated a linker layout difference. Setting 4 KiB maximum page size for the two observer fixtures restored the original hashes, including `3078cfab` for `blink.elf`. Verify with `python3 tools/cpu-observe.py --build build/cloud-board --verify-only`. The [nine samples](evidence/cpu-cloud.json) show substantial variation in coupled execution. No changes to guest software, RTL, scheduling or flight criteria.
- The first SystemC polling run hit the default 45 s host timeout about 15.6 ms into the 20 ms simulation. Keep `runs/clock-fixtures.0XXtb8YQ/systemc` as a partial capture. The retry used a fresh directory with `ALBATROSS_CLOCK_TIMEOUT=180` for host waits only.
- [Reproduction and results](direct.md#cloud-reproduction) for `runs/cloud-clock.Q21MvftP` include 20 compute windows, the full 666,656 polling transactions and two workers for the loaded runs. All 12 pairs and four controls passed on capture and offline verification. The inspector matched all 12 pairs independently. Open the [scope](evidence/lockstep-cloud.html) at 10 ms for the outstanding read and the [comparison](evidence/direct-cloud.html) for host timing. The embedded data and controls were checked with Node. Visual layout was not tested here.
- With the local tools active, `cmake --build build/cloud-board -j2` and `ctest --test-dir build/cloud-board --no-tests=error --output-on-failure` passed all 10 checks without skips. `./tools/cloud-test.sh` passed both portable CTests, the archive contracts, 12 comparison tests, scorer, replay and all five laptop hashes. The native display and audio suite and a fresh full Level 0 pair were outside this timing run.
- Next, interleave repeated polling boots on both paths. Separate model evaluation and log writes from dispatch and synchronization, starting with the 56.817 µs average gap between SystemC callbacks. The current controls cannot assign that entire gap to transport. Preserve the existing schedule and compare every stream before interpreting speed.

## Round 4 · Inside the hold

- Open [the new scope](evidence/poll-scope.html) at 10 ms. Move right ten nanoseconds to see read 333,323 complete. Four recorded world frames, 25 edge samples and separate replay and timing readouts are available offline. Chromium checks exercised both 375 and 1,150 pixel layouts, all four frames, the slider, replay rate, trial selections and playback.
- [Reproduction and timing](polling.md) cover 12 stepped polling boots and three separately instrumented controls at `runs/polling.ABhAjwBd`. Both offline verifiers passed. The inspector matched each of the 15 boots against the earlier unloaded stepped reference at `runs/cloud-clock.Q21MvftP/systemc/poll/stepped`. Sharing a logical CPU reduced median SystemC elapsed time from 50.681 to 18.125 s. The direct median was 1.578 s for 20 ms simulated. No real-time claim.
- The 10 ns shared-CPU regression exposed a startup deadlock. In the retained partial `early-9qklzu7i/0` both sides had logged window 1 while the coordinator awaited QMP. The coordinator now services windows during the start reply and still requires that reply. The connect loop also tolerates the interval between socket creation and listen. An early disconnect remains a failed boot. The negative test checks the actual driver refusal. The timing campaign predates these startup changes. After the fix, both board.lockstep and board.direct passed five consecutive runs each with the strict timing and failure checks in place.
- The profile targets are optional. A GCC 14 diagnostic in the external FIFO code is retained as a warning on the generated profile source only. The normal drivers keep fatal warnings. No upstream change, guest change, new level verdict or native display test.
- The owner requested a GitHub backup after each finished round. Save source and curated evidence to the private ALBATROSS work branch, verify the remote hash and leave main, raw run directories and the sibling lab untouched.

## Round 5 · Tern A1

- Abdullah asked us to design the UAV. The [Tern A1 study](tern.md) includes the design rationale, estimates, temporary AeromatiC++ changes and reproduction commands. The existing native deck and tapes retain the Cub. No new aircraft software, RTL, bus, sensor mapping or flight verdict.
- [Open the report](evidence/tern.html) locally. Select **0 W · 1.24 s** to inspect the spinning propeller at tick 248. Counting ramp ticks eliminated a tiny positive power residual from repeated subtraction. The untrimmed neutral case finishes near its initial height while turning more than 30° left.
- `./tools/cloud-test.sh` passed three portable CTests, the archive, comparison and scoring checks, four exact replay pairs and all five laptop matches. `ctest --test-dir build/cloud-board --no-tests=error --output-on-failure` passed 11/11 including live clock tests, also after workspace restart. No native SDL, audio or new full Level 0 campaign.
- All five fresh process pairs and complete reports agreed byte for byte between both builds in `runs/tern-review.ypMNdorg`. Regenerating the XML matched the tracked model in `runs/tern-check.je49iESx`. Blender 4.3.2 exported the scene and GLB in `runs/tern-study.TwUw5nPL/release`. Reimport gave 220 meshes and 1.56 m length. Chromium exercised both views, all four comparisons, eight quantities and time controls at 375 and 1,150 pixels.
- Review the [proposed boundary](tern.md#proposed-board-boundary-for-discussion) with Abdullah. Keep the cockpit, observer and aircraft separated. Ground handling and measured aerodynamic and propulsion data are still missing.

## Round 5 · Propeller table audit

- The initial study incorrectly attributed the residual 2,066 rpm to airflow sustaining the propeller. The [audit](tern.md#why-the-last-2066-rpm-need-a-warning) found positive absorbed power throughout. The propeller coasts down and reaches the table boundary at tick 372. The model cannot establish equilibrium beyond that boundary. No force coefficients or pilot inputs changed.
- `runs/tern-power.K25Tnaxa` holds five paired flights per build. Every original CSV field matched the previous study. Both fresh reports matched, including two new JSBSim diagnostics. The regression checks both pinned tables, all 1,629 out-of-range ticks and four in-range controls. Chromium exercised eleven quantities, both views, all pilot choices and the transition between ticks 371 and 372 at 375 and 1,150 pixels.
- After adding the diagnostics, `./tools/cloud-test.sh` again passed all three portable CTests and five reference comparisons. All 11 headless board-build tests passed without skips.
- The [viewer](evidence/tern.html) now retains all 2,000 samples per run. Use **Motor cut** then **Table limit**. Level 1 and the board interface remain open.

## Round 5 · The split reading

- Open [the replay](evidence/avionics.html) and toggle **Hold both bytes** and **Miss update** independently. The [interface proposal](avionics.md) covers six groups of simulated instruments, five candidate actuator outputs and pending hardware choices. There is no aircraft firmware, RTL, final interface or new level gate.
- The observer uses a fresh pair of 2,000-tick Tern roll flights. At 1.035 s a read can combine FF from #205 and 04 from #206 into −3.9375°/s. A stable word can still be stale. Both builds produced identical reports and 14,650 conversion field rows at `runs/tern-bus.mwivVKxr/final-{cloud,cloud-board}`. The existing Tern roll CSV remained byte-identical.
- The pinned rootless lab passed all 20 SPI/I²C adapter tests and both stock Linux single-guest integrations at `runs/tern-rack.mtxVp5m7`. The [SPI prefix](evidence/tern-spi.log) preserves the first three bytes of clock activity. Only the timing enters the offline experiment. The 25 MHz clock and 100 ns gaps give a 420 ns interval for mixed reads, versus 8 µs for the initial 1 MHz example. No Tern device was attached to these guests.
- `./tools/cloud-test.sh` passed four portable CTests, the archive, comparison and scorer checks, exact replays and all five laptop matches. `ctest --test-dir build/cloud-board --no-tests=error --output-on-failure` passed 12/12. Chromium exercised both schedules, time selection, instrument ages and independent switches at 320, 375 and 1,150 pixels. Native display, audio and a fresh full Level 0 pair were outside this study.
- Next review whether the IMU should latch a six-axis burst and expose a separate ready edge, then settle the sensor and actuator choices with Abdullah. A live test must inspect actual select, serial and AXI events. The offline sweep says nothing about meeting a flight deadline.

## Round 5 · Six axes, one conversion

- Abdullah agreed to dedicated SPI, separate data ready and a coherent six-axis IMU burst. The [prototype contract](imu.md) records the remaining assumptions. The new device and test initiator are host-side. The lab, VHDL and guest are unchanged.
- Open [the captured replay](evidence/imu.html) at **Across update**, byte 4. Six old bits have already crossed when the next conversion is admitted. AXI returns 0x17 at +130 ns. Read 2 carries 0x18. DRDY stays high across both selections until the second completes. Compare Before, Exact tie, After and Miss update. A ready level can cover multiple conversions.
- [Reproduction](imu.md#reproduce) uses two verified Tern roll processes and five pairs of fresh SystemC processes per report. All ten raw CSVs from `runs/imu-release.D4Y2TK3g/report` matched `runs/imu-check.e4DKR74r/report`. Chromium checked all 130 byte selections at 320, 375 and 1,150 pixels. The narrow layout now wraps the bit labels to avoid overflow.
- `./tools/cloud-test.sh` passed six portable CTests, the archive, comparison and scorer checks, exact replays and all five laptop hashes. `ctest --test-dir build/cloud-board --no-tests=error --output-on-failure` passed all 15 tests without skips. The offline audit rejects a changed bit even when the serial log, AXI and host agree on the wrong byte.
- Next agree on device-specific semantics and how Abdullah wants to bring the ready level into his PL design. No interrupt or guest sees this bench. The stock SPI model is driven by fixed test requests, separate from the flight clock coordinator. Native display, audio and a full Level 0 pair were outside this study. No Level 1 verdict.

## Round 5 · One sample behind

- Open [the replay](evidence/stream.html) at **Read 207**. Suppressing acquisition 206 changes the measured roll rate from +0.06250°/s to −0.40625°/s. A valid repeat arrives at the same simulated time as the fresh sample. DRDY stays low and status changes from 0x03 to 0x01. The other 1,999 reads match.
- [Reproduction and timing](imu-stream.md) cover the separate stepped Tern and SystemC processes. The paired study at `runs/imu-stream.NFMEPVhd/final` passed live and offline verification. Repeated traces matched exactly. A 210-step continuous clock control matched the accelerated version through recovery. Only the isolated SPI fixture used the shortcut. Each ten-second run had p99 above 5 ms.
- The initial bench parser accepted `1EMPTY` without a separator. It now requires canonical messages. Tests also reject missing, reordered and malformed requests, changed pin or bus events and an incorrect final boundary.
- `./tools/cloud-test.sh` passed all seven portable CTests, the archive, comparison and scorer checks, exact replays and all five laptop hashes. `ctest --test-dir build/cloud-board --no-tests=error --output-on-failure` passed 17/17. Chromium exercised all six axes and navigation at 320, 375 and 1,150 pixels. Native display, audio and a new Level 0 pair were outside this study.
- Next review how the ready level reaches Abdullah’s programmable logic and which device semantics to retain. The host initiator always reads on schedule. No ARM guest, interrupt delivery, aircraft software, new RTL or Level 1 verdict.

## Round 5 · One microsecond late

- Abdullah selected one shared I²C bus for pressure, compass and battery, GNSS serial, a separate shaft pulse input and five independent outputs for elevator, left and right ailerons, rudder and motor. The dedicated SPI IMU and separate DRDY remain. [Wiring and reproduction](harness.md) distinguish those decisions from the provisional device behaviours.
- In [the replay](evidence/harness.html) select **At falling edge**. The initial rounded schedule inflated a 1 µs delay to 5 ms and reversed the gyro sign at tick 207. Resolving travel inside the interval removes that artifact. Omitting the pulse changes the sign in both models. JSBSim still steps at 200 Hz with a single differential roll input. The symmetric tape matched the original roll flight field for field.
- **I²C timing** uses two fresh stock SystemC processes per case. The first attempt stopped at a device timer. The probe now resumes after draining due callbacks. The 100 kHz control with reset timeout shows four regular clock rises and a fifth on release. The byte count remains zero. At 400 kHz with reset timeout or 100 kHz with extended timeout, all 31 bytes complete. No Tern sensor was attached.
- At `runs/harness.Cxlg9Wjm`, `diff -qr` matched the live and portable captures, including all eight pairs of flights and three bus traces. `./tools/cloud-test.sh` passed eight portable CTests, the archive, comparison and scorer checks, exact replays and five laptop matches. `ctest --test-dir build/cloud-board --no-tests=error --output-on-failure` passed 21/21. Chromium checked both tabs, the chart, step controls, both scheduling choices, four pulse cases and three bus modes at 320, 375 and 1,150 pixels.
- Next prototype the world-side pressure device with shared-line failure and recovery controls. GNSS framing, shaft pulse details, motor arming and persistent loss remain open. No aircraft-side code, new RTL, Level 1 verdict, native display or audio run, or fresh full Level 0 pair.

## Round 5 · The borrowed clock

- Open [the pressure replay](evidence/pressure.html) at **read 7**. The barometer has a fresh conversion but the pitot holds their shared SCL low. Choose **Silent pitot** to see a valid reading at the same instant. With **Hold 10.7 ms**, select **Clock release** then step to read 8. The next fixed request succeeds without resetting the controller.
- [Device contract, evidence and reproduction](pressure.md) cover two independent pressure plugins on the stock I²C engine. Startup, address NACK, a short hold and a long hold are exercised alongside reads spanning two real byte rollovers. The bus timeout applies to one command. It cannot release another participant’s driver. The fixed fixture observes recovery only after the offending device releases the line.
- The eight CSVs in `runs/pressure.jGNmhv0n/live` matched the event records embedded in the final HTML byte for byte. That directory’s earlier viewer predates the clock release zoom. The live CTest repeated all eight processes with the final template. The portable checks sweep 56 publication positions and reject a mixed word even when pin data, AXI and host agree.
- `./tools/cloud-test.sh` passed 10 portable CTests, the archive, comparison and scorer checks, exact replays and all five laptop hashes. `ctest --test-dir build/cloud-board --no-tests=error --output-on-failure` passed all 24 tests. Chromium checked all four modes and 12 selections at 320, 375 and 1,150 pixels, including command zoom and the release view.
- Next add the compass and battery monitor to the shared bus. Keep the synthetic device addresses and status conventions open for review. The experiment uses a short recorded flight window and fixed host stimulus. No ARM guest, aircraft firmware, new RTL, flight verdict, native display or audio test, or fresh Level 0 pair.

## Round 5 · Four instruments, one clock

- The [shared I²C bench](shared.md) now connects all four agreed devices to the stock controller. Select **read 11** in [the replay](evidence/shared.html). The last three compass bytes cross AXI after the 2.010 s update. The earlier vector stays intact. Read 15 gets the new vector. A 10.7 ms pitot hold blocks seven requests. The final four reads match healthy data and timing.
- The eight CSVs in `runs/shared.yRc4gn5a/first` match the event data in the retained viewer. The first directory contains an early data-only export. The live test regenerated and verified the full report. Chromium checked all 17 selections in four modes at 320, 375 and 1,150 pixels.
- `./tools/cloud-test.sh` passed 11 portable tests, archive and comparison checks, exact replays and five laptop matches. `ctest --test-dir build/cloud-board --no-tests=error --output-on-failure -j2` passed 26/26, including the original pressure campaign. Rebuilt and repeated the extended signed pin checks and shared replay in both builds. No new Level 0 pair, native deck, audio, guest, RTL or Level 1 verdict.
- Next prototype GNSS serial framing and shaft edge delivery separately. Keep sensor encodings, startup, electrical assumptions and actuator loss behaviour provisional. The full I²C experiment is a fixed host schedule with synthetic sensors.

## Round 5 · The last byte

- Open [the replay](evidence/gnss.html) on **Message 5**. At 1.125 s all six measurements have arrived. The final checksum byte finishes 83.333 µs later. Cut that byte and advance to the next fix. The last verified position is now 525 ms old at the boundary.
- [Reproduction and protocol](gnss.md) cover 12 cases. All continuous and stepped SystemC transition logs matched the stimuli at `runs/signals.wk9fPYvr/gnss`. Both builds passed `gnss.replay` and the lab build passed `board.gnss`. Chromium checked the controls and byte selections at 320, 375 and 1,150 pixels. The pre-change portable suite passed with all five laptop matches.
- Next reuse the isolated fixture for shaft pulses. The GNSS format is provisional. No board UART, guest, RTL, native display, audio, fresh Level 0 pair or Level 1 verdict.

## Round 5 · The silent shaft

- In [the replay](evidence/shaft.html) toggle the omitted pulse on **Motor cut**. At 1.258719124 s the apparent speed changes between 5,165 and 2,590 rpm. The next interval agrees at 5,138 rpm. **Bench stop** and **Bench loss** produce identical ten-second signal histories with the same omission setting. One stops and the other keeps turning at 520 rpm.
- [Reproduction and assumptions](shaft.md) cover eight paired SystemC cases. The final live and portable reports matched exactly at `runs/signals.wk9fPYvr/shaft-final` and `shaft-portable`. The two recorded flights carry GNSS simultaneously. The two synthetic ramps isolate the shaft. Chromium checked motion, omission, time selection and the trace hash at 320, 375 and 1,150 pixels.
- `./tools/cloud-test.sh` passed 13 portable tests, archive and comparison checks, exact replays and five laptop matches. `ctest --test-dir build/cloud-board --no-tests=error --output-on-failure -j2` passed 30/30. Repeated the shaft tests in both builds after clarifying the speed labels. No native display, audio, fresh Level 0 pair, aircraft firmware, new RTL or Level 1 verdict.
- Next use one open-loop Tern timeline to compare the instrument and mechanical outputs with their isolated controls. The signal fixture uses preloaded edges. No board UART or shaft counter sees them yet. Pulse properties, electrical failure states and the serial format remain provisional.

## Round 5 · Two failures, one flight

- Open [the combined replay](evidence/rig.html) at tick 206. Restoring the missing right pulse changes the SPI roll reading from −0.65625 to +0.06250°/s. A 10.7 ms I²C hold blocks seven requests while leaving all 2,000 SPI reads and every flight row identical.
- [Reproduction and assumptions](rig.md) cover one SystemC timeline and a second JSBSim flight derived from measured PWM edges. The four combinations at `runs/breath.LwqqI9ov` verified. Repeated clean and held folders matched byte for byte. The combined noise, drift, lost conversion, blockage, short stretch, lag, jam, motor interruption, late pulse, cut GNSS and missed shaft trial also passed its signal checks.
- Chromium exercised 17 reads and 12 mechanical ticks in all four cases at 320, 375 and 1,150 pixels. `./tools/cloud-test.sh` passed 14 tests and five laptop matches. The full lab suite passed 31 of 32 initially. The new comparison used tuples for pin edges against JSON lists. Normalizing the excerpt to lists fixed it. `board.rig` then passed all four cases with unchanged hashes.
- Next bring the paired recordings to the native deck. The combined bench precomputes the inputs. No closed-loop aircraft execution, native display or audio check in this checkpoint, fresh Level 0 pair or Level 1 verdict.

## Round 5 · Tern in the flight deck

- Run `./fly tern-loss`, press **T** and compare `./fly tern-demo` at acquisition 206. The [deck](tern-deck.md) shows separate servo travel and the archived gyro word and AXI time on matching input histories. New Tern tapes carry their own model ID. Both 2,000-tick flights matched the rig at the CSV precision. The Cub formats remain unchanged.
- Abdullah approved [the synthetic instruments, five-channel output policy and Level 1 criteria](first-breath.md). The next step is to implement the world-side interlock and private scorer. Only Abdullah’s future board controller can fly a qualifying run.
- At `runs/breath.LwqqI9ov` the portable script passed 15 tests, archive checks, replays and five laptop matches. The full board-enabled suite passed 33/33. The rootless [native build](CLOUD.md#optional-rootless-tern-display) uses a separate SDL with dummy audio. The Tern SDL check exercised the jump, resized the display and saved and replayed the 209-tick branch. Inspected the offscreen frames. A full desktop run overlapped relinking, so a fresh run was required. No physical input, speaker or GPU validation, active aircraft workload or new Level 0 pair.

## Round 5 · First Breath review

- Open [the 201-sample window](evidence/first-breath.html) locally or run `./fly first-breath`. A 60 s neutral pilot recording reached 264.993582° at tick 806. Step back to 265.006457°. All 12,000 rows were reviewed. The [private scorer](first-breath.md#watch-the-first-crossing) reports **INELIGIBLE** for this source. Only unit tests supply artificial board replies.
- The [shared receiver](rig.md#motor-interlock) implements the approved 45 ms rule. The simulation treats loss on any wire as a global trip, gives timeout priority at a tie and requires five fresh widths before a new enable. Compare `./fly tern-timeout` with `./fly tern-reenable`. Identical PWM histories, first different flight row at tick 217. No live enable signal is assigned.
- The six SystemC trials passed, including re-audit of both new recordings at `runs/breath-finish.w93PW4ia`. The initial board suite passed 37/37. The subsequent deck changes share the receiver and compare four 2,000-row flights. The first restart assertion used a row list modified by the corruption test. Changing the negative tests to damage copies preserved the history. The targeted checks then passed. Chromium exercised all 201 steps and four controls at widths 320, 375 and 1,150. Inspected phone and desktop frames.
- `./tools/cloud-test.sh` passed 19/19, archive checks, four exact replay pairs, 96,000 Iron Bird rows and all five laptop matches. `ctest --test-dir build/cloud-board --no-tests=error --output-on-failure -j2` passed 37/37 again after the deck changes. Source and browser evidence backed up on private `work` at `87ce0b6`.
- The 35 s desktop watchdog expired twice on Listening Post and electric Black Box using software GL. The cloud build uses [a 180 s offscreen allowance](CLOUD.md#optional-rootless-tern-display). The default and all flight limits are unchanged. `LP_NUM_THREADS=3 ctest --test-dir build/native -j2 --no-tests=error --output-on-failure` passed 29/29 with dummy audio.
- On the first native capture the compass rounded both sides to 265°. Added [the precise paused heading](evidence/first-breath.png) using the scorer’s signed error. Inspected both sides and the enable event. The automatic jump matched a direct snapshot at 806 byte for byte. All three native recordings matched the headless recordings. After this display change both Level 1 tests passed in each headless build and the five native checks matching `^(level1[.]|world[.]tern-|world[.]components)` passed.
- Next connect Abdullah’s first aircraft logic, beginning with SPI and DRDY. Repeat the [live integration checks](first-breath.md#clock-and-integration-checks) before attempting Level 1. No fresh Level 0 pair, live aircraft controller, real display, speakers or physical aircraft validation in this round.

## Round 6 · Flight dynamics audit

- Open [the audit](evidence/flight-audit.html) locally. At 5,200 rpm and 270 W input, JSBSim gives +49.01 W surplus and the UIUC interpolation gives −39.94 W. APC's simulation shares a source with JSBSim. All four bracketing UIUC coefficients give negative surplus. Only 2,046 of 12,000 neutral evaluations overlap the selected pair of sweeps. No installation data exist. Preserve the discrepancy and [request ground evidence](flight-audit.md#ground-evidence-still-needed) before changing any coefficients.
- The old gradient switch left Tern dynamics unchanged even with opposite air rotation. The build now includes the equivalent air roll in two aerodynamic terms. Compare `./fly tern-front` with `./fly tern-front-control` at 4.465 s for a 4.019° gap. A pre-change 2,000-tick recording replayed exactly. Tests cover legacy branching and reject relabelling that trajectory. The new private observer and deck flag the first table overrun in `./fly tern-timeout` at 1.775 s.
- [Reproduction](flight-audit.md#reproduce) at `runs/audit.vOA7ABEw`. The first HTTP client received 403 from APC. Curl retrieved all 11 pinned files in a fresh directory. The study reproduced on all three builds. Offline tests check table limits, loads and rotor updates across 20,000 evaluations. Chromium exercised 181 power inputs and both 121-sample windows at widths 320, 375, 760 and 1,150. Inspected desktop and mobile layouts, plus native coupled, control, legacy and limit frames. Both native gust tapes matched portable bytes.
- `./tools/cloud-test.sh` passed 20/20, archive checks, four exact replay pairs, 96,000 Iron Bird rows and five laptop matches. `ctest --test-dir build/cloud-board -j2 --no-tests=error --output-on-failure` passed 38/38. `LP_NUM_THREADS=3 ctest --test-dir build/native -j2 --no-tests=error --output-on-failure` passed 30/30 using software GL and dummy audio. No skips. After increasing display precision near zero, reran the Chromium checks and `tern.audit` on all builds. No fresh Level 0 pair, live aircraft workload, physical controls or flight tests.

## Round 7 · The last microsecond

- Open [the viewer](evidence/last-microsecond.html) locally at 69.999 ms and press **+1 µs**. [Reproduction and ground evidence](interlock-audit.md). In the 270 W case the 200 Hz power history changes by 1.35 J across a 0.00027 J change in ideal energy. Six trip times replay identically. The seventh crosses a step. Keep raw edges.
- A caller resuming a half-open grant directly with a falling edge could erase a pending 45 ms expiry. The old receiver left 33.75% motor at 50 ms in the reproducer. Both call orders now cut power. The bench and deck already settled grants first. The new tests failed against the old header. GCC AddressSanitizer and UndefinedBehaviorSanitizer passed the 30,090-case [receiver sweep](../tests/outputs.cpp). Fifteen ten-second [edge replays](../tests/output_flight.py) check all channels around the deadline.
- The [fixed-step comparison](evidence/trip-resolution.csv) at 70 ms shows 18.279 rpm error for the late cut relative to the 1 µs numerical reference. Averaging power experimentally reduces it to 0.229 rpm. Preserve the existing model while checking off-grid restarts, loads and electrical behavior. The result cannot settle the rotor discrepancy. No change to Level 1, no new echo pair and no physical flight validation.
- Local logs at `runs/boundary.kR3PKKlk`. Chromium exercised all 5,001 positions and three controls at widths 320, 375, 760 and 1,150. Inspected phone and desktop layouts. The browser test initially reused page globals between widths. Fresh page contexts passed.
- `./tools/cloud-test.sh` passed 21/21, archived checks, four exact replay pairs, 96,000 Iron Bird rows and five laptop matches. Board and native suites started before the separate resolution test was registered. `ctest --test-dir build/cloud-board -j2 --no-tests=error --output-on-failure` passed 38/38 and `LP_NUM_THREADS=3 ctest --test-dir build/native -j2 --no-tests=error --output-on-failure` passed 30/30 on software GL with dummy audio. After building the new target, `ctest -V -R '^tern[.](trip-resolution|output-flight|outputs)$'` passed 3/3 in both builds. No skips.

## Round 8 · One pilot, nine flights

- Abdullah clarified the goal. Build a memorable simulation with readable code, reproducible experiments and a strong first visit to the repository. Real aircraft deployment is outside scope. Keep the simulation limits visible. The private work branch remains the backup destination. Round 6 and 7 are at `de34060` and `3516e0a`.
- Start at [the README](../README.md). The [gallery](GALLERY.md) preserves the longer native and board walkthroughs. [Prism](prism.md#try-it-without-a-build) opens at tick 10,753. Try **First 1 m · +24**, then **Peak spread**. The browser replays 1,203 samples per path, including both exact landmarks. For the live integrations or branching, use `./fly prism`.
- At `runs/tour.pvKwFcpD`, the fresh Ocean tape matched the laptop hash. `python3 tools/prism.py` recreated the checked-in page and independently checked 432,000 pair distances across 108,000 positions. `./tools/cloud-test.sh` passed 22/22, archived checks, four exact replay pairs, 96,000 Iron Bird rows and five laptop matches. After formatting the embedded data, rebuilt the application and ran `ctest -R '^prism[.]viewer$' --no-tests=error --output-on-failure` in the cloud, cloud-board and native builds. All passed. This round changed no flight dynamics or board execution. Full native and board suites are recorded in Round 7.
- Chromium blocked local file navigation on this host. Loaded the same HTML directly into fresh browser pages. Verified all nine selections, landmark jumps, seek, playback, pause, orbit drag and overhead view at widths 320, 375, 760, 860 and 1,150 pixels. Inspected mobile and desktop frames and a local GitHub-flavored Markdown rendering. No profile edits or public deployment.

## Round 9 · Host boundary review

- Started from `f7b269b` on both remote branches. [Reproduce the 19-boot experiment](host-bridge.md#reproduce-the-timing-study). Raw logs are local under `runs/host.pAACPIE9/compare`. The [summary](evidence/rtl-study.json) records the binaries used before the deck rebuild. Direct and LTO matched SystemC for each schedule and the earlier cloud observations. LTO won one of four pairs, median 3.183 s versus 3.099 s for 20 ms of polling. Leave it optional. Different schedules still interrupt different guest instructions.
- [Same-edge deselect](imu.md#the-final-falling-edge-must-be-visible-while-selected) can deliver correct bytes while leaving DRDY high. Added retry and overlap checks. Stock hold was 70 ns in all 2,000 bursts. At [2.000 s](rig.md#an-exact-5-ms-tie) a device timer and three coincident pin edges belonged to the new grant. Retain the strict upper bound. Reproduce with `ctest --test-dir build/cloud-board -R '^board[.]rig-boundary$' -V`.
- Isolated [archive matching](tern-deck.md) from the simulation. Inspected the loss replay at 1440 × 900 and 1080 × 675 on software GL. Run `./fly tern-loss` and press **T**. The archive still showed FFD6 at 1.035002290 s. Documented odd-rate truncation if slow travel is extended to the ESC. The [loaded battery](tern.md#one-pack-for-the-bench-and-deck) and [live bridge](host-bridge.md#minimal-live-runner-plan) are proposals. No aircraft code, new Level 0 pair or Level 1 result.
- Built both targets with two jobs. With software GL, dummy audio and `LP_NUM_THREADS=3`, ran `ctest --test-dir build/native -j2 --no-tests=error --output-on-failure` (32/32) and the same command in `build/cloud-board` (41/41). No skips. Repeated `world.tern-controls` with frame capture. Rechecked raw traces with `python3 tools/rtl_study.py --verify runs/host.pAACPIE9/compare`. All four offline polling checks passed with a missing lab build directory.
- `ALBATROSS_JOBS=1 ./tools/cloud-test.sh` passed 22/22 with no skips, the archived checks, four exact replay pairs, 96,000 ordered Iron Bird rows and all five laptop hashes. No reference was regenerated in Git.

## Round 10 · QEMU dispatch

- Started from `e71f821` on work. [Reproduce the study](dispatch.md#reproduce). The clean emulator relink matched the original hash. Separate cache, deferred encoding and buffered trace builds preserved the direct defaults. A pilot skipped the packet encoder’s legacy ID assertion. Stopped the pilot, restored that check and reran all direct cases against the same six fresh SystemC controls.
- `python3 tools/dispatch.py --verify runs/dispatch.4GuSmchs/final/study` rechecked 80 boots. All direct observations matched the stepped SystemC references, including both IRQ schedules. The uninstrumented pairs ran on logical CPU 0 with per-thread affinity checks. Cache won 6/6 without added load (median paired time −13.62%) and 3/4 with competition (−9.30%). The packet and buffer results reversed direction under load. Keep the variants opt-in.
- The [profile build](../board/clock/dispatch/profile.patch) separates TCG, GP0 setup, engine, completion through timer restart, sync callbacks and unassigned time. Both clocks balance. One terminal sync inside GP0 completion explains 666,659 TCG entries and 666,658 returns. No guest, aircraft, upstream lab, Level 0 path or flight criteria changed. Abdullah put TernPack and the live bridge on hold.
- `ALBATROSS_JOBS=1 ./tools/cloud-test.sh` passed 22/22, archived checks including four new dispatch tests, four exact replay pairs, 96,000 Iron Bird rows and five laptop hashes. Built with two jobs and ran `ctest --test-dir build/native -j2 --no-tests=error --output-on-failure` (32/32) and the same in `build/cloud-board` (41/41). Software GL and dummy audio, no skips. Use `python3 tools/dispatch.py --report docs/evidence/dispatch.json` to see the breakdown offline.

## Round 11 · Cache repeat

- Starting at `8bf1e14`, ran [ten four-boot blocks](cache-repeat.md#reproduce) and four fresh IRQ boots. Reused six raw SystemC controls. Caching won 5/6 idle and 3/4 loaded pairs. The loaded improvement fell inside the observed identical-binary spread. Leave it optional.
- The capture wrapper returned a nonzero status after printing the report. The saved study was complete. Independently ran `python3 tools/cache_repeat.py --verify runs/cache.8D4gSCsa/study` and `python3 tools/dispatch.py --verify runs/dispatch.4GuSmchs/final/study` successfully. Both rechecked raw observations including microscope and sleep.
- `./tools/cloud-test.sh` passed 22/22, archived checks including two repeat tests, four exact replay pairs, 96,000 Iron Bird rows and five laptop matches. Inspected the rendered chart. Only experiment scripts, offline tests and documentation changed. Full board and native suites last ran in Round 10.

## Round 12 · Cut and restart

- Starting at `2fdebe7`, [ran 60 integrations](restart.md#reproduce) under `runs/restart.EfmoGm35`. Added a read-only propulsion roll moment accessor. Checked the five edge sequences against the existing recorder, including nominal energy draw and publication at 110 ms. The two late cuts benefit from averaging, but the early 85 ms restart has a slightly larger rpm error and the mean biases current by 14–15 counts. The experiment leaves all production integration and sensor behavior unchanged.
- `./tools/cloud-test.sh` passed 23/23, archive checks, four exact replay pairs, 96,000 Iron Bird rows and five laptop hashes. Built with two jobs. Ran `ctest --test-dir build/native -j2 --no-tests=error --output-on-failure` (33/33) and the same in `build/cloud-board` (42/42), software GL and dummy audio, no skips. The saved CSV also passed the recorder check. No new Level 0 pair, live bridge or loaded pack.

## Round 13 · Same bus, different instruction

- [Reproduce the 162 boots](irq-alignment.md#reproduce). The raw run at `runs/irq.njcRd5kQ/study` used the same driver, firmware and model hashes as Round 10. Every SystemC/direct pair matched. Only 32 of 81 intervals kept the cross-interval observations. At 11, 1,331 and 3,993 ns, all bus and UART bytes matched despite a different interrupted instruction. Saved a small [counterexample](evidence/clock/same-uart).
- `python3 tools/irq_alignment.py --verify runs/irq.njcRd5kQ/study` reproduced the report from raw logs. Three new offline tests passed with and without a board build. `python3 tests/clock_diff.py` passed 12 tests and `python3 tests/clock_contract.py contract build/cloud` passed. Full suites last ran in Round 12. New scripts and evidence only. No timing claims or default changes.

## Round 14 · Observer timing

- [Reproduce the 50 boots](irq-holds.md#reproduce). The first batch stopped before the guest ran in the 3,990 ns sync / 10 ns hold case. The SystemC worker reported connection refused while the launcher timed out in QMP. Preserved that incomplete capture. A fresh complete run at `runs/holds.9naMOeNd/repeat` passed `python3 tools/irq_holds.py --verify runs/holds.9naMOeNd/repeat`.
- Eight of 20 stepped schedules changed the uninterrupted observations. SystemC and direct agreed within all 25 schedules. The archived tests check the divergence at the WFI interrupt even when the bus and UART agree. No lockstep acceptance rule or schedule changed.
- `./tools/cloud-test.sh` passed 23/23, all archived checks including both new hold tests, four exact replay pairs, 96,000 Iron Bird rows and five laptop matches. Ran the inspector on the 8 and 10 ns cases. First change at GP0 request 180. Native and board suites last ran in Round 12.

## Round 15 · Before the first instruction

- From `0f5cff7`, reproduced a refusal with the old private SystemC worker. Added bounded initial retry on ECONNREFUSED only. The first test could exit on a missing clock flag, so the final [startup regression](../tests/clock_startup.py) requires Remote-Port traffic before closing the session. Rebuilt `clock-entry` and `clock-entry-profile`. The latter was compiled only.
- [Ten repeats](clock.md#before-the-first-instruction) passed. Ran `ctest --test-dir build/cloud-board -R '^board[.](clock-.*|stalled-clock|lockstep|direct|cpu-fixtures)$' --output-on-failure --no-tests=error -j2` (8/8, no skips). Repeated and verified both studies at `runs/ready.0wFmbXea/{alignment,holds}`. The only difference in the two complete summaries was the worker hash, now `4a361d4c`. Those 212 boots never needed a retry.
- At `runs/ready.0wFmbXea/schedules` used `tools.dispatch` to capture and audit all six continuous and stepped SystemC references. Matched Round 10 and checked all ten direct IRQ cases twice. No new performance comparison. Only the private clock worker changed. The full portable suite last ran in Round 14 and full native and board suites in Round 12.

## Round 16 · Two schedules

- [Ran the IRQ checks](dispatch.md#check-just-the-two-irq-schedules) from `36bce97` under `runs/guard.aNN1kVWt/quick`. All 14 boots passed. Verified again without a board build. Rejected five corrupted copies and both mismatched verification modes. No polling, load workers or timing claim in this mode.
- Reverified the full Round 10 and 11 raw studies with the refactored reference checks. All 12 offline dispatch, repeat, alignment and hold tests passed. No changes to board execution, guest code, performance defaults or model versions.

## Round 17 · One more turn

- From `d4d0aeb`, [recomputed turn crossings](shaft-phase.md#reproduce) by inverting decimal cumulative RPM totals. The reference matched every existing rise. Holding the preceding speed produced a 125th turn where the replay stops after 124 full turns. No changes to the harness, live code or physical assumptions.
- `python3 tests/shaft_replay.py build/cloud`, the same command with `build/native`, and `python3 tests/shaft_replay.py build/cloud-board --systemc` each passed seven tests. SystemC sees only the unchanged tape. `./tools/cloud-test.sh` passed 23/23, archived checks, four exact replay pairs, 96,000 Iron Bird rows and five laptop matches.

## Round 18 · A pulse in transit

- From `2b1f19d`, ran [both offline calculations](shaft-phase.md#reproduce). The original phase summary still matched byte for byte. The 5 ms delay preserved complete periods but moved one powered rise and fall beyond 10 s. Selecting the first rise after the fault time on the shifted clock removed turn 111 instead of 112.
- `python3 tests/shaft_replay.py build/cloud`, the same command with `build/native`, and `python3 tests/shaft_replay.py build/cloud-board --systemc` each passed nine tests. They check the original histories and compare the alternatives offline. No new board input, live shaft implementation or model version. Full portable checks last ran in Round 17.
- Reviewed the [reader-only prerequisites](host-bridge.md#minimal-live-runner-plan). Only `board/level0/echo.vhd` is tracked. No reader top or completion signal is available. Preserve the hold on TernPack and live integration. Review the acquisition interface when supplied. The shaft proposals need a separate decision before binding.

## Next independent work

- Keep the conflicting rotor evidence visible. Check independent airfoil and electrical data when available. Validate terrain registration and the equivalent roll approximation independently. Keep new physics independently switchable.
- Keep the manual deck usable as the observer. Extend the fixed acquisition 206 jump to live aircraft traces once available. Maintain a strict separation between private truth and the board-facing process.
- Preserve the approved synthetic devices and Level 1 criteria. Validate the real wiring and shaft scheduling with Abdullah when the aircraft interface is available.

Generated output directories are ignored by Git. Only the private ALBATROSS work branch is authorized for these backups.
