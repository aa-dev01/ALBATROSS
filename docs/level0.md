# Level 0 · The truth test

**PASS on the authorized number echo.** The result covers the full recorded world state, the observed board transactions and their simulation timestamps on this build. No claim is made about an interrupt-driven controller, all internal ARM state or a real aircraft.

## Agreement and order of operations

The revised agreement requires two fresh 60 s worlds at 200 Hz, including a busy host for run two. Each must return exactly 12,000 words in order. A lost, delayed beyond its step, duplicate, stale or wrong reply fails. Any byte difference in the two simulation traces fails. A host timeout protects against a missing peer. The old 60 s wall cap is gone. **1.00× and p99 ≤ 5 ms are targets only.** No new hard speed limit has been set.

1. Cold-start a JSBSim process, a SystemC process with the synthesized VHDL and a QEMU Cortex-A9 process with the bare-metal C loop. Use a new socket, memory and model instance for each run. Settle the PL to 50 µs with the ARM waiting for word zero. Start wall timing after startup.
2. Hold the world at tick `i`. Ask for the current simulated probe reading. The seed is 26061948. The test holds the stick centered, throttle at 65%, with gusts, noise, bias drift and delay enabled. Ground truth stays in the world and audit trace.
3. Apply the word below after settling the current PL edge. Advance SystemC to the next absolute 5 ms frontier. On a changed tag, VHDL accepts the outstanding read. QEMU runs the C load, barrier, store, barrier and branch. The VHDL commits the write to GPIO. The next read blocks.
4. Require the exact input observation, one read and one write response in that order, two completed transports, one correct output transition, the correct final GPIO word and the exact requested time. A stale GPIO latch alone cannot release the world. The world independently checks the returned GPIO word and advances JSBSim once. No returned value moves a control surface.
5. Save the input, all simulated probe fields including transaction counts, transition list and times, and one complete world row. Repeat 12,000 times. Require clean shutdown, matching QEMU disconnect clocks and exact byte equality of the two trace files. Per-step host times and process metadata stay separate.

## Temporary test wiring

| Boundary | Signal and meaning |
|---|---|
| World to runner | `sample` yields decimal tick and byte. Bits 6–0 are floor of twice the observed speed in m/s, clamped to 0–127. Bit 7 is one on even ticks. |
| Runner to PL | `switches[7:0]` carries the byte. `buttons[4:0]` carries the tick modulo 32. Both remain stable for the whole interval. Initial tag is zero. |
| PL to ARM | GP0 read at `0x43c00028`. Upper 19 bits zero, then five button bits, then eight switches. A repeated tag holds ARREADY low. |
| ARM to PL | Unchanged 32-bit value to `0x43c00008`. The echo requires all four write strobes. Bad addresses or partial writes return an AXI error. No interrupt line is active. |
| PL to world | Registered `gpio_observed` at the first new BVALID. The runner sends `advance WORD` to the world, which rejects a second sample in flight, an incorrect word or an advance without a request. |
| Time | One picosecond SystemC resolution, 100 MHz FCLK. After the 50 µs warmup, sample and reply were at +10 ns and +40 ns on every measured step. The next host boundary is +5,000,000 ns. |

The held tag is a diagnostic device. Aircraft packet layout, units, sample timing, buses, reset levels, actuator semantics and failure responses await the sketch. [C echo](../board/level0/echo.c) · [VHDL echo](../board/level0/echo.vhd) · [clock implementation](../board/level0/rig.hpp) · [runner](../tools/level0.py)

## Three clocks, three answers

| Quantity | Baseline | Busy laptop |
|---|---:|---:|
| Correct replies | 12,000 | 12,000 |
| Missing or incorrect replies | 0 | 0 |
| PL and world duration | 60 s | 60 s |
| Normalized QEMU clock at exit | 60,052 ns | 60,052 ns |
| Wall duration | 768,908,845 ns | 1,193,654,222 ns |
| World seconds per wall second | 78.03 | 50.27 |
| p99 step | 149,060 ns | 265,659 ns |
| Longest measured step | 992,552 ns | 2,019,661 ns |
| Host busy | 8.02% | 61.02% |
| Background arithmetic workers | 0 | 8 |

Each worker consumed 1.18–1.19 CPU seconds during the loaded interval on the Ryzen AI 7 350. Host busy comes from the aggregate Linux CPU counters, excluding idle and I/O wait. The runner uses a monotonic wall clock. It includes local IPC, validation, the world step and trace formatting. p99 is rank 11,880 of 12,000 sorted step times. The wall total also includes timing bookkeeping. Boot, load warmup, final file close and comparison are outside that interval.

Both 12,001-line traces including the boot row have SHA-256 `2161df0a8f6920eadfe6048a141bb6ea9d4b6dd8428226c59b3be5f9af9db1bc`. The runner compares the bytes directly. [Final report with executable hashes](evidence/level0.json) · [Separate guest instruction observations](cpu.md)

### Why that speed is possible

The ARM is stalled on its next AXI read for almost the entire model interval. With ARVALID held, ARREADY low, reset released, no pending write, read response or write response, the echo has no register that changes on a clock edge. No timers or free-running counters exist in this RTL. The clock driver sleeps until a relevant input changes or a timed wakeup keeps the event queue live. It resumes on the next 10 ns grid point. Time still advances to the requested SystemC frontier. The same shortcut on a PWM generator, timer or sampled sensor could silently delete behavior.

A separate [comparison](../tests/clock_equivalence.py) checked **515** observations against continuous clocking, including all 256 switch bytes, all 32 button patterns, a repeated tag, off-grid frontiers and an 11 ms hold. All non-wall observations matched. [20 full 5 ms intervals](evidence/clock-profile.json) took a median **251.995 ms** of instrument time with continuous clocking, **0.0197×** over those 20 intervals. The stalled clock took a median 27.587 µs for the same instrument calls. This reference sample is shorter than the two scored runs. The stock polling firmware had previously completed only 23 intervals per trial in about a minute. Those historical partial trials remain under `runs/clocked/`.

QEMU `-icount shift=0` assigns nominal time to instructions. The Remote-Port exit line reports `QEMU_CLOCK_VIRTUAL` relative to its peer base. It moved approximately five nanoseconds per returned word. A minute of world time therefore says very little about CPU time available to a running flight program. The [stock IRQ investigation](lab-observations.md) also exposed two guest-visible times for the same interrupt case. **The next engineering problem is a deterministic clock contract for real work.** Keep timing reports separate until that contract exists.

## Reproduce

From the repository root after the full build, use a unique output path. A missing file, failed startup or invalid load cannot produce a pass.

```bash
out="runs/level0-$(date +%s)"
python3 tools/level0.py --output "$out"
cmp "$out/1/trace.txt" "$out/2/trace.txt"
sha256sum "$out"/{1,2}/trace.txt
python3 tests/clock_equivalence.py build/native --profile
```

Each numbered directory contains `trace.txt`, `timing.csv`, `board.log` and `world.log`. The first is the simulation record, the second is for latency analysis. The logs keep diagnostics and the normalized QEMU clock. Optionally add `--clock continuous` to a fresh invocation of the paired runner to evaluate every edge. The reference measurement suggests about 100 minutes for two such runs before additional load effects. The normal paired test used the stalled clock.

The original lab binary and stock blink path remain available through `board/probe.py --mode blink`. [Stock probe details](board-investigation.md)
