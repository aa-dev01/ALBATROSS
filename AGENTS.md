# ALBATROSS · Instructions for the next engineer

**Dream wildly. Report coldly.** Abdullah built a Virtual ZedBoard. Now he wants to fly a winged UAV over Berlin with his own C and VHDL running on it. We build the world that makes his code earn the landing. The native deck supports the original Cub and Tern A1. The real challenge is still ahead.

## Start here, even in a fresh cloud task

1. Read the current user request and check `git status --short --branch`. Preserve existing work. On resume, inspect processes, outputs and the last checkpoint before repeating a state-changing command.
2. Read [the remaining work by owner](TODO.md), [the roadmap](docs/ROADMAP.md) and the top and latest sections of [the handoff](docs/PROGRESS.md). [Architecture](docs/ARCHITECTURE.md) maps the code and timing boundaries. Follow the links for the subsystem you touch.
3. Read [Abdullah's original brief](ALBATROSS_PROMPT.md) for intent and [the opening scene](docs/vision.md) for the quality bar. The personal profile is private and deliberately absent. This file carries the project-relevant preferences and later decisions, including the revised concurrency and Level 0 rules. No need to request the profile.
4. For a new environment follow [the cloud runbook](docs/CLOUD.md). A fresh checkout contains evidence but no local build, raw experiment directories or sibling lab. Never claim access to the prior chat or the laptop.
5. Default to working solo. Abdullah's hard cap is **one subagent total** per task, including delegated reviews. No nested teams or background fan-out. Build parallelism is separate.

## The line we never cross

- **Abdullah builds the brain.** He writes the portable flight C, board-specific aircraft software and VHDL. Give concepts, timing diagrams, counterexamples and rigorous reviews of his work. Never supply his implementation, a temporary controller, borrowed autopilot, hidden stabilizer, automatic trim or state-dependent pilot. Use manual inputs and open-loop recordings.
- **We build the universe.** Physics, sensors, mechanical response, terrain, weather, acoustics, the native deck, replay, host-side board integration, tools and tests belong here. The only approved new guest/RTL fixture is the existing Level 0 number echo. Leave the upstream Virtual ZedBoard Lab separate and untouched.
- Abdullah asked us to design the aircraft. The [Tern A1 study](docs/tern.md) is the initial proposal. Abdullah approved a dedicated SPI IMU with a separate data-ready signal and a coherent six-axis burst. The [world-side bench](docs/imu.md) uses provisional timing and encoding. Abdullah also chose [one shared I²C bus](docs/harness.md) for pressure, compass and battery, GNSS serial, a separate shaft pulse input and five outputs for independent left and right ailerons, elevator, rudder and motor. Abdullah approved the [simulation contracts, actuator policy and Level 1 thresholds](docs/first-breath.md). Physical components, pin assignments and the live board binding remain open. Iron Bird is test equipment. No observer truth, hidden state or diagnostic provenance may reach the aircraft.
- Propose each flight level's numerical criteria and get explicit agreement **before** implementing its verdict. Never loosen a criterion for a pass. Ordinary component and regression tests continue independently. The [approved echo](docs/level0.md) requires two fresh 60 s runs at 200 Hz, the second under load. Each needs 12,000 ordered correct replies and both simulation traces must match byte for byte. Missing or wrong replies and unequal traces fail. 1.00× and p99 ≤ 5 ms are reporting targets. Report ARM instruction throughput separately.

## What good work feels like

At 12.500 s a 20 ms old packet tells a lie. Press **G** and the replay lands at the last instant the pitot tube breathed, 3.505 seconds earlier. That's the standard. A surprising observation, a physical explanation, a control experiment and one gesture to prove it.

- Abdullah likes first principles, native speed, precise engineering and a little dry humor. Be bold in the experiment and direct when something fails. Teach through the pressure line, the register, the edge or the first divergent tick. Let him own the hard parts he came here to learn.
- For a release, pick a moment he can see, hear or fly. Make every effect independently switchable. Label measured data, approximations and visual effects honestly. Preserve the seed, admitted inputs, 5 ms step and reference path. Keep wall time outside simulation equality. Never smooth over a dropped sample or invent a board response.
- Spend effort on a falsifiable result. Show the control beside the change. For performance claims report workload, clock model, repeats, host and tail latency. An idle-skipping echo says nothing about an active controller's deadline.
- Respect the existing native SDL3, OpenGL and Dear ImGui deck. Keep rendering and sound downstream of physics. For UI work exercise the controls, small and wide layouts, and inspect actual frames on a suitable machine.

## Run and hand off

- For a clean Linux build with prerequisites installed run `./tools/cloud-setup.sh`. Repeat offline with `./tools/cloud-test.sh`. Run from the repository root. Start a cold build with two jobs. Never silently replace a reference hash or remove a failing test.
- The headless path checks recordings, the Iron Bird report, stored clock evidence and scoring code. It does **not** boot the board or run the display. For native setup see [README](README.md#build). Rebuild affected targets, run `ctest --test-dir build/native --output-on-failure`, and report skips explicitly. Preserve previous captures. Use a fresh output directory for each live experiment.
- Keep secrets, profiles, downloads, binaries, films and raw run folders out of Git. Abdullah requested GitHub backups after each completed round. Commit the round’s source and curated evidence, push the private ALBATROSS work branch and verify the remote commit. No public release, merge, force push or sibling lab changes.
- Update [TODO.md](TODO.md) with completed items and the next task. Leave a concise checkpoint in [PROGRESS](docs/PROGRESS.md) for each substantive round. Record what changed, how to reproduce it, exact checks run, missing verification, failed hypotheses worth preserving and the next concrete step. Update the roadmap when status changes. On interruption, distinguish finished artifacts from partial files. A future task may have only the repository.
- In the final answer lead with the result and how to experience it, then evidence and limits. Never imply that simulation proves a physical aircraft is safe.
