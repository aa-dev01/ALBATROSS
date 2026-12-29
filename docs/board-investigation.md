# What the stock board can tell us

These are the initial stock blink measurements. For the completed test with the separate authorized C and VHDL echo, see [Level 0](level0.md). The examples below use the launcher's default `--mode blink`.

The question for Level 0 is whether one command can cross real emulated logic and come back before the world advances. Two clocks and one stopwatch matter here. A fast answer on the LED tells us very little about the cost of the rest of a flight step.

This investigation covers Virtual ZedBoard Lab revision `141b98a1194f454abf54e057d19d16ea11561d5f`. Paths beginning with `src/`, `firmware/`, `designs/`, `cmake/`, `tests/` or `apps/` below refer to that lab. ALBATROSS supplies the [instrument](../board/probe.cpp) and [launcher](../board/probe.py). All of the guest program, startup, linker script and RTL come unchanged from the lab. No aircraft signal assignments or control laws are defined here.

## Run the instrument

From the ALBATROSS root, after preparing the pinned lab dependencies as in the lab README, build the full sibling source tree once. The normal full ALBATROSS build can include the same target. This isolated build only needs the diagnostic.

```sh
tools/build-lab.sh
cmake -S . -B build/bridge -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DALBATROSS_BOARD=ON -DALBATROSS_WORLD=OFF
cmake --build build/bridge --target albatross-board -j4

printf 'send 90 3\nsend 100 2\nuntil 100000000\n' |
  python3 board/probe.py --build build/bridge

# A separate cold run. One complete 5 ms PL interval after warmup.
printf 'tick 90 3 5050000000\n' | python3 board/probe.py --build build/bridge
```

With a different lab location, set `VZLAB_ROOT` when running the build script and pass the same absolute source path to CMake as `-DALBATROSS_LAB=...`. For an alternate full build use `-DALBATROSS_LAB_BUILD=...`. Rebuild both sides after changing lab feature flags. The SystemC platform has a private C++ layout conditional on DMA, SPI, I²C and GEM. Mixing incompatible headers and archives is unsafe.

The launcher starts one QEMU and one SystemC process under the current user, using a fresh private directory for Remote-Port. It reads no aircraft files. Send newline-separated decimal commands, consuming each JSON reply before sending another. QEMU and SystemC diagnostics go to stderr. EOF exits. On a lost reply end the session and start a fresh process. Never retry a command against an uncertain simulation frontier.

| Input | Effect |
|---|---|
| Startup, no command | Emit `ready` after reset, read and write activity, and a fixed 50,000,000 ps warmup frontier. |
| `send SW BTN` | Present values after the current settled edge. Stop on the first new GPIO value or after 100 µs of PL time. This is a latency diagnostic only. |
| `tick SW BTN END_PS` | Present the values once, then simulate through the specified absolute PL timestamp including all intervening cycles. |
| `until END_PS` | Keep current inputs and simulate through the specified absolute PL timestamp. |

SW is 0–255 and BTN is 0–31. END_PS must be strictly in the future. A too-short horizon can leave requests in flight. One command is never guaranteed to produce one change. The firmware only writes on first iteration or when its XOR result changes. For example, `90 3` followed by `91 2` gives the same LED byte 89. Vary consecutive XOR values to make each returned edge distinguishable.

| Reply field | Meaning |
|---|---|
| `op`, `start_ps`, `time_ps` | Command and actual SystemC frontiers. Startup begins after an initial 1 ps endpoint reset pulse. |
| `switches`, `buttons` | Values read back at the external input signals. |
| `sample_ps`, `sample` | First rising RVALID carrying this input word on RDATA during this command, or null. A bus observation, before any conclusion about instruction completion. |
| `gpio`, `change_ps`, `changes` | Final GPIO low byte, first transition time or null, and every observed `[ps, byte]` transition during this command. |
| `reads`, `writes`, `transactions` | Cumulative AXI read and write responses and completed router transports. An asserted response can precede the return from the corresponding transport. |
| `wall_ns` | Monotonic host duration spent applying inputs and advancing the instrument. Excludes parsing, reply formatting, the outer world and transport to that world. Keep it outside the deterministic trace. |

The expected data path for `send 90 3` is concrete.

```text
World-side diagnostic token
  └─ SW 0x5a and BTN 0x03 on SystemC signals
       └─ PL samples 0x035a at INPUTS, address 0x43c00028
            └─ GP0 / Remote-Port → Cortex-A9 reads 0x035a
                 └─ Stock blink loop computes 0x5a XOR 0x03
                      └─ ARM writes 0x59 over GP0 to GPIO, address 0x43c00008
                           └─ PL asserts write response, observed LEDs = 89
```

This uses the compiled VHDL register bank and real emulated program. The observer never generates the answer. In the stock model only the GPIO write response can coincide with a changed GPIO after boot, so observing BVALID rising suffices. That assumption would need review for different RTL.

## Timing evidence and its limits

In a local run of the first command above, the PL started at 50,000,000 ps, presented RDATA 858 at 50,020,000 ps, and changed GPIO to 89 at 50,050,000 ps. That is a 50 ns **simulated** round trip. A 5 ms step still owes the other 4,999,950 ns of PL activity. At 100 MHz the full interval contains 500,000 fabric cycles. The guest keeps polling during that interval.

Measure three quantities separately.

1. **World throughput.** Divide simulated flight duration by the elapsed wall time of all complete world → board → world exchanges. Include world work, IPC and validation. In fixed-step mode require the measured PL duration to agree with the requested flight duration. The [Level 0 runner](../tools/level0.py) owns qualification. A `send`-only experiment never qualifies.
2. **Board throughput.** Divide the difference in `time_ps` by 1,000 times the sum of `wall_ns` over the same commands. This isolates PL seconds per instrument wall second. The stock GUI snapshot's `cycles` is PL time divided by 10,000 ps (`src/arm/worker.cpp:325`).
3. **Guest polling cost.** For only the compiler and binary below, estimate instruction slots per instrument wall second using the difference between two snapshots after startup. Compute `(13 × Δreads + 2 × Δwrites) × 10⁹ / Σwall_ns`. These counts are derived from observable responses and disassembly, with partial loops at the interval boundaries. They are neither direct retired-instruction counts nor a peak CPU rating. Changes in register access patterns can radically alter the result.

```sh
sha256sum build/bridge/board/blink.elf
arm-none-eabi-objdump -d build/bridge/board/blink.elf
```

ARM GCC 15.2.0 at `-O2 -marm` produced `3078cfab94c847236b5b02f74226ebc68d3856aceb03f33abc1ee8113359c38f` here. Recheck whenever the ELF changes. The loop executes the nine instruction positions from `0x100164` through `0x100184` inclusive (counting the conditional ORR position), then optionally the store and DSB at `0x100188` and `0x10018c`, then four positions from `0x100190` through `0x10019c`. A changed output adds a write and two instruction slots. Waits for the remote MMIO response dominate this workload.

The 100 MHz clock belongs to the FPGA model. The lab starts QEMU with `-icount shift=0,align=off,sleep=off` and a nominal 1,000 ns synchronization quantum. The former assigns one nominal nanosecond per guest instruction and allows virtual time to jump over sleep. Neither option models a Cortex-A9 pipeline or guarantees the CPU and PL clocks share a frontier. The lab's own `docs/PHASE2A.md:61–63,242–251` documents the clock domains. Our wrapper fences **SystemC time** and the external world. QEMU can run ahead until a blocking transaction or synchronization. No instruction-level barrier, deterministic ARM interrupt timing, full RAM snapshot, or cross-machine bit-equivalence follows from this experiment.

## Why this path

| Lab source | What matters for ALBATROSS |
|---|---|
| `cmake/Arm.cmake:16–51`, `tests/arm/entry.cpp`, `tests/arm/boot.py` | The stock VHDL is synthesized via GHDL and Verilated into `vzlab_arm_native.so`. The lab already exposes a host-side static library and a direct-entry pattern. We link that library outside the lab and use its direct-boot hardware description. |
| `boards/zedboard/phase2a/hardware.dts`, `src/arm/platform.cpp:42–66,185–215` | One Cortex-A9, channel 7 for GP0, reset via SLCR. The router decodes the 4 KiB aperture at 0x43c00000. SystemC drives the AXI-Lite pins. |
| `designs/arm/lab_axil.vhd:55–95`, `firmware/template/example_blink.c:9–21` | The input read returns switches in bits 7–0 and buttons in bits 12–8. The guest performs the transform. A GPIO write updates the registered output. |
| `src/arm/worker.cpp:529–540,625,668–676`, `src/control/arm_pair.cpp:54–59,130–155` | In a normal ARM session, `inputs` is admitted at current time + 1 ps. ARM `step` and `advance` are rejected. The supervisor uses process pause and resume. Wall-clock polling of `vzlabctl status` cannot place a request at an exact future PL edge. |
| `src/arm/platform.cpp:14–41` | The Remote-Port endpoint pauses on unavailable socket I/O. The instrument polls for readiness and runs only the remaining SystemC interval. It settles outstanding delta cycles before observing or admitting another token. |
| `include/vzlab/plugin_v1.h:80–100`, `src/spi/engine.cpp:6–20`, `apps/ctl/main.cpp:60–70,104–107` | The old plugin document predates the ARM path. Public device callbacks have explicit pins, timers and bounded telemetry. The SPI and I²C engines instantiate concrete device graphs. Their supervisor overrides select Linux profiles. A standalone C plugin cannot turn the stock bare supervisor into a tick-controlled aircraft bus. |
| `src/arm/model_abi.h`, `src/arm/platform.hpp:72–83`, `tools/user_rtl.py:1480–1548` | The ARM RTL boundary is private. The importer accepts some wider optional ports but the stock platform carries eight switches and five buttons. Custom flight signals need an explicit design once the aircraft sketch arrives. |

For a separate upstream smoke check in a full build, run these from ALBATROSS. They exercise stock programs and are independent of the instrument.

```sh
lab="${VZLAB_ROOT:-$PWD/../Virtual_ZedBoard_Lab}"
python3 -B "$lab/tests/arm/boot.py" --build "$PWD/build/zedboard"
python3 -B "$lab/tests/uart/integration.py" --build "$PWD/build/zedboard" --case bare
```

The boot check exercises interrupts. The UART check exercises a transformed serial request but bypasses PL. For a live supervisor comparison, launch `python3 -B "$lab/scripts/lab.py" --profile bare --build "$PWD/build/zedboard" --headless --capture --firmware "$lab/firmware/template/example_blink.c"`. Use the printed socket with `build/zedboard/vzlabctl --socket "$SOCKET" inputs 90 3`, then `status` for signal 18 after the guest reacts. Ctrl+C ends that separate launcher.

## What to investigate next

Separate the cost of a blocking remote MMIO access from the cost of running an idle fabric. Measure the latter with an existing sleep/interrupt workload and the same absolute frontiers. A faster host-side polling client would leave the expensive emulated polling loop intact. Any future batching or idle skipping needs independently checked edge equivalence for the actual RTL. Keep the existing gate fixed and retain failures. Defer sensor buses, timing, command semantics, and all guest implementation to the aircraft interface review.
