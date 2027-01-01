# When one nanosecond changes the program

**Follow-up, 28 December.** [Resumable world steps](lockstep.md) now preserve pending transfers across intermediate 5 ms boundaries. The one-shot results below remain the reference.

**ALBATROSS clock study · 27 December 2026**

In the [trace inspector](evidence/clock-replay.html), switch from **Aligned** to **+1 ns**. The first interrupt still reads tick 459. The CPU has moved from `0x1002fc` to `0x100300`. Click **Inspect read #23**. The read started one nanosecond later and finished on the same FPGA clock edge. Switch to **Polling** to see a later counter change from 962 to 961.

The distinction matters for replay. A stable final answer can conceal two different executions. At a fixed interval every measured paired execution repeated. Across intervals, just three of the thirteen reproduced the 1 ns reference. The [machine-readable results](evidence/clock-study.json) include the ten intervals that disagreed.

This is an isolated host experiment on the existing Virtual ZedBoard Lab diagnostic. It leaves the lab checkout, installed emulator, manual flight deck and Level 0 protocol intact. No flight software or aircraft register layout was added.

## Compare saved captures

From the repository root, run the [read-only comparison](../tools/clock_diff.py) with Python 3.10 or later. No display, board build or network is needed. The default pair is `early-irq` and `late-irq`. The first two commands below deliberately exit 1. The last is a control and exits 0.

```bash
python3 tools/clock_diff.py
d=docs/evidence/clock
python3 tools/clock_diff.py --json "$d/commit-first" "$d/warp-first"
python3 tools/clock_diff.py "$d/reference-10ns" "$d/reference-10ns"
```

| What the original probes recorded | Early IRQ | Late IRQ |
|---|---|---|
| Last shared QEMU event, #10 | ACK 61 at 5,496 ns | ACK 61 at 5,496 ns |
| Next QEMU event | IRQ receipt at 5,496 ns | SYNC 62 at 6,496 ns |
| First interrupted PC | `0x1002f4` | `0x1002f0` |
| Last shared bus event, #26 | IRQ asserted at 4,940 ns | IRQ asserted at 4,940 ns |
| First changed bus event, read #23 at `0x43c00024` | `0x201` at 5,520 ns | `0x265` at 6,520 ns |
| First guest report after boot | Tick 513 | Tick 613 |

The read completed 1,000 ns later in the second run, exactly 100 periods of the 100 MHz counter. Both wire packets carry `pl_ns=5940`, while both **bus** logs place the rising edge at 4,940 ns. These observations locate a difference in delivery order. Sorting by the packet timestamp would obscure it. The explanation of the original offset and scheduling race is [below](#2-a-reply-can-overtake-its-interrupt).

**Reading the output.** Each stream has its own common prefix and first unequal pair. Positions count recorded events from one, excluding host startup lines. An end marker means one capture ran out of rows. A gap does not by itself establish which recorder dropped or added an event. The tool preserves QEMU log order even at equal timestamps. It reports the last common ACK with a matching request, or a common clock SYNC strictly before both changed bus times when a transfer clock exists. The historical captures lack that clock. No global order is inferred across files.

The CLI compares the QEMU event sequence, IRQ receipts and entries, bus segments, UART, clock schedule, GP0 transfers, saved IRQ extract, worker and any `world.alb`. Separate views matter. Compare `reference-10ns` with `aligned` to see different sync schedules with all 184 GP0 transfers matching. Optional QEMU sync and idle probes are compared only when present on both sides. Worker windows, pin counts and simulated stop totals count. Host `wall_ns`, socket names and startup banners do not. The terminal SystemC and direct RTL picosecond fields share one label.

**Shutdown control.** Compare `commit-first` with `late-irq`. The QEMU probes, bus and UART agree. The disconnect clocks differ at 142,051 and 210,051 ns, so the command exits 1 and reports that observation separately. The stock runner stops the processes after noticing PASS. A different shutdown time alone cannot establish a changed guest decision. For paired runs the tool compares the normalized clock sampled by QEMU's `rp_exit` on both paths. SystemC disconnects a socket and the direct driver completes in process.

Exit 0 means the observed records match, 1 means at least one difference, and 2 means unequal coverage without an observed difference, no comparable events, or an input error. Missing files on both sides stay marked unavailable. Two identical captures can share a defect. Use the [clock contract](../tests/clock_contract.py) for integrity checks and the [comparison tests](../tests/clock_diff.py) for deletion, corruption and host-time controls.

## The clocks

| Measurement | Definition |
|---|---|
| ARM work | QEMU raw `icount` on one virtual Cortex-A9, one modeled nanosecond per guest instruction with `shift=0`. This is an instruction accounting convention. It has no pipeline, cache or physical A9 frequency calibration. |
| Bus wait | Sum of completion time minus request time for every blocking GP0 transaction in the SystemC kernel. These waits advance virtual time without adding instructions. |
| Idle | QEMU advances to a timer deadline while the CPU sleeps. The traced binary records each jump separately. |
| FPGA time | Continuous 100 MHz FCLK in the stock SystemC/RTL platform. The kernel uses ps, the wire protocol uses whole ns. |
| Host time | Monotonic time from entering the worker loop after platform setup through settling the last request. Includes the remaining QMP startup handshake, host scheduling, synchronization, continuous clock evaluations and in-loop logging. Excludes process launch, final log flush and offline analysis. |

For a completed boot the accounting identity is `virtual ns = raw instructions + GP0 wait ns + idle ns`. The clean emulator derives idle by subtraction. On the instrumented path the verifier also sums every idle jump and checks the result independently. At a common stop, QEMU ns × 1,000 must equal the recorded kernel ps. Agreement there alone says nothing about earlier events, so the verifier checks the entire trace.

## Three failures, in order of discovery

### 1. The last twelve instructions

The [earlier observation](lab-observations.md) showed two return values for one wait-for-interrupt (WFI) test. Instrumentation captured both orderings without injecting a delay. The [hashes](evidence/clock/originals.sha256) for `commit-first` and `warp-first` match the earlier bus and UART results B and A respectively.

| Same stock firmware | [Commit first](evidence/clock/commit-first/qemu.log) | [Idle advance first](evidence/clock/warp-first/qemu.log) |
|---|---:|---:|
| Instruction count used for the idle jump | 10,014 | 10,002 |
| Idle jump | 988 ns | 1,000 ns |
| Sync request 287 | 11,002 ns | 11,014 ns |
| Actual FPGA interrupt | 15,760 ns | 15,760 ns |
| Timestamp in the original wire packet | 16,760 ns | 16,760 ns |
| QEMU receipt and exception entry | 17,002 ns | 17,014 ns |
| GP0 read 247 completed | 17,020 ns | 17,040 ns |
| Tick printed by the ARM | `0x67f` | `0x681` |

The WFI helper published `halted` while the final translated block was still being counted. The main loop could compute the next idle jump with twelve instructions missing. Counting them after the jump advanced virtual time a second time for that tail. In the private QEMU build, the idle jump waits until the round-robin CPU loop has committed the block and cleared its current-CPU pointer. The [probe patch](../board/clock/probes.patch) can also widen this race with a real 2 ms host delay after `halted`. It never advances virtual time itself.

### 2. A reply can overtake its interrupt

With only the idle guard, both boots asserted the compute interrupt at 4,940 ns in SystemC. The original packet reported 5,940 ns because a 1,000 ns local offset was still present. In the [early boot](evidence/clock/early-irq/qemu.log) the interrupt arrived after acknowledgment 61 at 5,496 ns. In the [late boot](evidence/clock/late-irq/qemu.log) the CPU reached request 62 at 6,496 ns first. Read 23 returned `0x201` or `0x265`. That is a hundred FPGA ticks before the first WFI.

The pinned `libremote-port/remote-port-tlm.cc` sends the reply between `pre_sync_cmd` and `post_sync_cmd`. The original loosely timed implementation may wait for the FPGA in the latter hook. The [paired worker](../board/clock/entry.cpp) advances the kernel in the former hook, pauses the Remote-Port process, drains the remaining same-time signal updates, then releases the acknowledgment. Wire timestamps come directly from the kernel. A wire arriving during a blocking transfer advances QEMU up to that edge before the GIC sees it. The AXI reply charges only the remaining wait.

### 3. Running before the first timer

An [unpaused loaded boot](evidence/clock/unpaused/bus.log.clock) requested GP0 at 383 ns without the 100, 200 or 300 ns syncs. It printed PASS. The verifier rejected that batch. The timer is started by a main-loop poll notifier. The [runner](../tools/clock_study.py) now launches the paired side paused, completes a QMP round trip, checks the CPU model and zero instruction count, then starts execution. It also sets the interval on a private device tree. A CLI-only change left the original 1,000 ns device property active. Every actual periodic request must match the effective interval, shortened only at the terminal deadline.

### Before the first instruction

The [hold study](irq-holds.md) first stopped at QMP startup with the guest still paused. The SystemC worker log showed an earlier failure, `clock-entry: Connection refused`. On a Unix stream socket the pathname appears at `bind()`. A client can see the file before the server calls `listen()`. We reproduced the refusal by separating those two calls. The failed boot alone cannot establish exactly when the server called each one.

The [private clock worker](../board/clock/entry.cpp) now retries only an initial `ECONNREFUSED` for up to one wall second, closing the failed descriptor before each new attempt. There is no test connection that could consume QEMU’s single peer. The wait ends before platform creation and any advancement of the guest clock. A missing socket, invalid path or disconnected session still fails. This change is local to the private SystemC worker. The direct driver, Level 0 instrument and upstream lab keep their original startup paths.

The [regression](../tests/clock_startup.py) waits for the first actual refusal before enabling the listener. It requires traffic on the accepted socket, closes it and rejects any reconnection. A second listener stays unready through the deadline. The final case omits the socket entirely. Reproduce in the [board build](direct.md#repeat-on-the-prepared-cloud-host) with

```sh
cmake --build build/cloud-board -j2 --target clock-entry
ctest --test-dir build/cloud-board -R '^board[.]clock-startup$' --repeat until-fail:10 --no-tests=error --output-on-failure
```

All ten repetitions passed. Rerunning the [alignment](irq-alignment.md) and [hold](irq-holds.md) studies produced identical recorded results across 212 fresh boots, with only the worker binary hash changing. None of those fresh boots logged a retry. The controlled refusal establishes recovery.

## Trial design and outcome

One independent 1 ns calibration boot proposed an interval. Each of the 13 intervals then got 40 new 25 µs boots, split equally across clean, stretched WFI, loaded clean and loaded stretched configurations. The batch with eight local arithmetic workers averaged 61.1% host busy, up from 9.7%. The firmware and netlist identities stayed fixed.

- **520 interrupt boots.** For each interval, all 40 matched the first boot byte for byte on the bus log, all clock rows, the IRQ observation lines and UART. Simulation counters also matched. Host durations, process names, socket paths and optional internal probes are separate. All 260 stretched boots had the compute and WFI wire receipts before their corresponding ACKs. Their logged idle jumps summed to the independently inferred idle time.
- **60 controls.** The installed, probed original and WFI-perturbed original each ran 20 times on the stock worker. The installed version printed WFI ticks `0x681` thirteen times, `0x67f` six times and `0x61b` once. Both probed variants also produced `0x61d`. The distribution is observational. A new run can have different frequencies.
- **12 longer boots.** Three baseline and three loaded cold starts per 5 ms workload. Each workload matched its own full trace across all six starts, including all rotated bus segments.

### Finding a shorter replay

At the 1 ns reference, two IRQ assertions occurred outside a blocking access. The gaps from the preceding GP0 completions were `4,960 − 970` and `15,020 − 11,030` ns. Their greatest common divisor was 3,990 ns. The polling IRQ occurred right at an AXI completion. Since a transfer restarts the sync timer, this gives a candidate alignment. Each trial reruns the real hardware model and the real ARM program. No recorded IRQ, value or instruction is injected.

| Sync interval | Periodic and terminal requests | Compute / poll / WFI ticks | Baseline median | Same observations as 1 ns |
|---:|---:|---|---:|---|
| 1 ns | 21,014 | 459 / 962 / 1,465 | 292.81 ms | Reference |
| 10 ns | 1,967 | 459 / 962 / 1,465 | 35.97 ms | Yes |
| 257 ns | 75 | 471 / 973 / 1,488 | 8.08 ms | No |
| 1,000 ns | 18 | 460 / 963 / 1,467 | 6.20 ms | No |
| 3,990 ns | 5 | 459 / 962 / 1,465 | 6.68 ms | Yes |
| 3,991 ns | 5 | 459 / 961 / 1,464 | 6.40 ms | No |

Across intervals the comparison includes raw UART and bus records, every GP0 start and completion, IRQ packets and entries with interrupted PCs, instruction totals, wait totals and simulated end times. The deliberate change is the sequence and count of periodic sync messages. It does not compare the entire CPU register file or RAM. The [aligned trace](evidence/clock/aligned/qemu.log) and [worker totals](evidence/clock/aligned/worker.log) show 8,617 instructions, 3,802 ns of bus wait and 12,581 ns of idle time in 25,000 ns.

**A 43.8× speedup for this diagnostic** compares the baseline clean medians at 1 ns and 3,990 ns. It excludes calibration. This only works for the observed timer sequence. At 3,991 ns the first handler interrupted a different PC, even though its read returned the same tick. The clock setting belongs in every replay identity. Never apply the learned value to a new aircraft or fault scenario without its own reference check.

The [81-interval follow-up](irq-alignment.md) gives a stronger counterexample. At 3,993 ns the complete UART and bus logs match the reference and the first exception interrupts a different instruction.

## Five milliseconds of useful work

The 1,000 ns setting here is the original lab interval. The workloads use the existing, hash-checked [CPU fixtures](cpu.md). The spin case enters the NOP and branch at `0x1001c8` with the RTL continuously clocked in reset. Polling boots the original blink example and uses the running AXI peripheral. Both workloads evaluate the FPGA clock continuously.

| Workload | Simulated instruction count | GP0 wait | Median wall time | ARM instructions per wall second | Speed |
|---|---:|---:|---:|---:|---:|
| NOP / branch | 5,000,000 | 0 | 283.0 ms | 17,666,810 | 0.01767× |
| Same, loaded | 5,000,000 | 0 | 446.3 ms | 11,202,114 | 0.01120× |
| Register polling | 2,166,845 | 2.833155 ms | 2,278.5 ms | 951,012 | 0.00219× |
| Same, loaded | 2,166,845 | 2.833155 ms | 3,661.9 ms | 591,727 | 0.00137× |

Polling completed 166,656 transactions. Each one rescheduled the periodic timer. The first version stopped on the next access at 5,000,013 ns. The [emulator patch](../board/clock/clock.patch) now caps each timer at the requested horizon and sends a terminal sync if the last AXI reply itself lands on it. The peer holds that request while settling the last updates, then disconnects. Both clocks stopped at exactly 5,000,000 ns on every measured boot. A transaction spanning the requested boundary is rejected. Supporting that case requires retaining an in-flight bus operation.

The approved [Level 0 echo](level0.md) exercises a different clock path. Its [new regression](evidence/level0-after-clock.json) still matches both original 12,000-step traces byte for byte. The 1.00× and 5 ms p99 goals remain informational. These single-window experiments do not estimate a 200 Hz flight-loop p99.

## Run or inspect

From a prepared native checkout with the full pinned lab, install the device tree utilities (`fdtput`), GNU patch, Ninja and the lab's QEMU build dependencies. The private builder copies the bootstrapped QEMU source under `build/clock-qemu/`, verifies the affected upstream files and caches three local binaries. It never replaces the lab installation. Reserve roughly 1 GB per cached build and 170 MB per full set of logs.

```bash
./tools/build-clock.sh
cmake --build build/native -j4
ctest --test-dir build/native --output-on-failure -R 'board.clock-'
out="runs/clock-$(date +%s)"
python3 tools/clock_study.py --output "$out"
python3 tools/clock_study.py --verify "$out"
python3 tools/clock_report.py "$out" "$out/replay.html"
```

Use `--repeats 1 --windows 1` for a shorter exercise, which still loads the machine in its second batch. The default CTest contract uses the [stored 10 ns boot](evidence/clock/reference-10ns/). The live test skips when the opt-in emulator has not been built. It also checks an intentionally impossible 390 ns stop inside the 383–400 ns access. Neither test starts load workers.

The completed local run is `runs/clock-study-phase1/`. Use `python3 tools/clock_study.py --verify runs/clock-study-phase1` to recheck the raw evidence without booting a CPU. The output directory is ignored by Git. The compact [summary](evidence/clock-study.json), selected traces and [interactive report](evidence/clock-replay.html) remain in the project.

## Boundary of the result

This establishes repeatability for one in-order GP0 master, a specific interrupt fixture, three execution modes and two application workloads. The idle guard and instruction bias are host emulator changes. The test makes no claim about Linux, two cores, DMA, arbitrary RTL, physical hardware, QEMU snapshots or sustained flight. The exact stop is one-shot. The next step is a resumable world barrier that can pause at a 5 ms boundary in the middle of a transfer, resume without duplicating a write, and match a continuous reference across many consecutive windows. Keep the aircraft connection open for Abdullah's sketch.
