# Inside one QEMU polling boot

**Reading a process setting 666,656 times was the most promising lead.** Reusing the clock configuration already validated at startup reduced elapsed time in all six unloaded pairs. The median paired reduction was **13.62%**. The first pair alone improved by 39.3%. The [independent repeat](cache-repeat.md) found substantial variation even between identical binaries. Keep the default.

[Saved measurements](evidence/dispatch.json) · [Run the experiment](../tools/dispatch.py) · [Inspect a transfer crossing a hold](polling.md)

To compare wall and CPU time from a checkout, run `python3 tools/dispatch.py --report docs/evidence/dispatch.json`. This prints the paired results and exclusive profile bins without a build.

## Three changes, measured separately

Each pair starts two new guests. One uses a clean relink that matches Round 9’s direct QEMU byte for byte. The other changes one thing.

| Experiment | Only change from the direct control |
|---|---|
| [Cache](../board/clock/dispatch/cache.patch) | Test the already validated positive stop time instead of calling `getenv("ALB_AXI_CLOCK")` at each GP0 entry. The pinned machine sets the stop only when clock mode is enabled. |
| [Packet](../board/clock/dispatch/packet.patch) | Delay `rp_encode_busaccess` until the Remote-Port path needs a packet. Keep the legacy requester-ID assertion, transaction ID, tracepoint, address handling, clock checks, waits and timer restart. Keep the original environment lookup. |
| [Buffer](../board/clock/direct.cpp) | Give each of the two file streams a 256 KiB buffer before opening it. Flush both before announcing every hold. Preserve row formatting, 12,000-transaction rotation and close checks. Use the control emulator. |

The [builder](../tools/build_dispatch.py) checks source hashes and relinks existing objects. Each variant has a separate directory. A preliminary packet patch skipped the legacy encoder’s ID assertion. We stopped that pilot, restored the assertion and repeated all direct runs. Only the corrected runs and unchanged SystemC controls enter this study. None of these variants is selected by ordinary builds.

### The paired measurements

For each change the runner alternated control first and candidate first, rotating which change ran first each round. Each percentage is the median of the individual pair ratios minus one. Negative means less time. CPU is QEMU process user plus system time measured by the parent at child exit. It excludes the separate world and load processes.

| Change | Load | Wall time | Process CPU | Faster | Individual wall changes in order (%) |
|---|---|---:|---:|---:|---|
| Cache | None added | −13.62% | −13.93% | 6/6 | −39.3, −6.3, −16.1, −6.9, −26.7, −11.1 |
| Packet | None added | +6.73% | +5.90% | 2/6 | +26.4, −14.3, +9.8, +3.6, −1.5, +39.7 |
| Buffer | None added | +5.92% | +6.47% | 2/6 | −14.3, +10.0, +1.8, +11.5, +11.7, −0.1 |
| Cache | Contended | −9.30% | −9.07% | 3/4 | −15.1, −21.1, +20.3, −3.5 |
| Packet | Contended | −11.18% | −9.28% | 3/4 | −17.0, −18.7, −5.3, +13.6 |
| Buffer | Contended | −23.42% | −23.52% | 3/4 | −43.4, −33.5, −13.4, +4.6 |

Packet and buffer reverse direction under contention. Even for cache, the loaded median elapsed times taken separately are almost identical. Keep every pair, including the slow first boot. The data cannot establish how much time one environment lookup costs.

Each cell below shows **control → candidate**. Each statistic is a median across boots for that arm. The wall interval runs from launch through recording save and exit. Release p99 is only the largest of the three post-startup gaps in each boot.

| Change | Load | Wall s | Million ARM instructions/s | Sim / wall | Release p99 ms |
|---|---|---:|---:|---:|---:|
| Cache | None added | 2.469 → 2.076 | 3.514 → 4.180 | 0.00811× → 0.00964× | 640.2 → 526.5 |
| Packet | None added | 2.277 → 2.435 | 3.807 → 3.578 | 0.00879× → 0.00826× | 586.4 → 640.4 |
| Buffer | None added | 2.109 → 2.229 | 4.119 → 3.888 | 0.00951× → 0.00897× | 566.4 → 574.6 |
| Cache | Contended | 4.557 → 4.569 | 1.903 → 1.904 | 0.00439× → 0.00439× | 1,284.5 → 1,329.4 |
| Packet | Contended | 4.643 → 4.238 | 1.886 → 2.046 | 0.00435× → 0.00472× | 1,120.2 → 1,061.0 |
| Buffer | Contended | 5.332 → 4.072 | 1.635 → 2.133 | 0.00377× → 0.00492× | 1,480.3 → 1,059.0 |

On this AMD EPYC 9V74 cloud host, Linux 6.18.64 exposed five logical CPUs with a four-CPU quota. QEMU ran on CPU 0. The [launcher](../tools/clock_study.py) checked every live emulator thread’s affinity at the first hold. The coordinator and world retained their original masks. Two busy workers pinned to CPUs 0 and 1 imposed direct competition on CPU 0. Host busy fractions spanned 21.3–27.5% and 42.2–57.5% respectively. Pinning does not isolate a virtual CPU from host scheduling.

## Where the dispatch time went

The [profile patch](../board/clock/dispatch/profile.patch) uses the **ordinary direct driver**. Neither the timed binaries nor this driver include the Round 9 per-evaluation probes. The [exclusive counters](../board/clock/dispatch/dispatch.inc) sample CLOCK_MONOTONIC and CLOCK_THREAD_CPUTIME_ID together at each transition. The profiler rejects a thread change. When a callback enters a nested region the parent stops accumulating until return. Two additional profiles per load condition sit outside the timing pairs.

| Region | Entries per polling boot | Unloaded wall / CPU ms | Contended wall / CPU ms |
|---|---:|---:|---:|
| TCG execution outside measured callbacks | 666,659 | 919.57 / 922.77 | 2,127.33 / 1,014.58 |
| GP0 entry up to engine call | 666,656 | 444.35 / 432.16 | 1,108.59 / 491.86 |
| Engine access including RTL, trace and any world wait | 666,656 | 1,437.90 / 1,430.68 | 1,921.62 / 1,378.49 |
| Completion through timer restart | 666,656 | 406.90 / 397.27 | 1,779.85 / 498.64 |
| Sync timer callback outside engine sync | 1 | 0.0046 / 0.0035 | 0.0045 / 0.0041 |
| Engine sync | 2 | 7.49 / 0.61 | 3.67 / 0.23 |
| Unassigned between scopes | — | 616.51 / 609.76 | 1,219.30 / 668.89 |
| **First TCG entry through terminal sync** | | **3,832.73 / 3,793.27** | **8,160.35 / 4,052.69** |

These are arithmetic means of the two profiles. The ledger balances in integer nanoseconds before rounding. Unassigned time includes scheduling, execution budgets, locks and work between calls. The paired clocks are read sequentially. Across millions of short scopes, CPU can slightly exceed wall within one bin. Clock reads and instrumentation cost remain in the measurements. Use the uninstrumented pairs for speed comparisons.

There were **666,658 TCG returns**. The last GP0 completion reached the stop time while restarting the timer, so the terminal barrier called engine sync and exited inside the last TCG invocation. That explains both the missing return and the extra sync. Timer callbacks alone are a poor explanation for polling cost. The IRQ runs are different. The 1 ns profile recorded 21,014 timer callbacks and 8,620 TCG returns. The 1 µs profile recorded 19,996 callbacks and 209 returns.

## What was verified

The 80 boots comprise six SystemC controls, ten direct IRQ checks, sixty uninstrumented polling boots and four polling profiles. Each 20 ms polling boot runs the 100 MHz fabric with a modeled 1 ns per guest instruction, 1 µs sync and four 5 ms holds. It completes 666,656 transactions. The clock balances at 8,666,845 instructions plus 11,333,155 ns of waits.

For each schedule the auditor reconstructs continuous and stepped SystemC runs, allowing only extra syncs on the hold grid. The stepped observations match the [Round 9 hashes](evidence/rtl-study.json). Every direct variant matches its stepped reference byte for byte across all bus segments, transfer clocks, IRQ extracts, UART and applicable world recording. The auditor also compares hold messages, handshake counts and virtual clock totals. The microscope uses 25,000 one-nanosecond holds over 25 µs. Sleep spans 20 ms and exercises compute, poll and WFI. [Their interrupt PCs differ](host-bridge.md#what-stayed-observable). Equality is required within each schedule.

These diagnostics exercise the host bridge. They cannot establish flight-computer throughput, real-time operation or Level 1.

## Reproduce

Use the [prepared board environment](direct.md#repeat-on-the-prepared-cloud-host) with both private emulators, the matching GCC/Ninja build tree and at least 5 GB of free space. Keep the host free of unrelated builds during capture. Choose an allowed logical CPU.

```bash
source .deps/zed-host/activate
export ALBATROSS_CLOCK_BUILD="$PWD/build/cloud-board" ALBATROSS_CLOCK_TIMEOUT=180
cmake --build "$ALBATROSS_CLOCK_BUILD" -j2
cmake --build "$ALBATROSS_CLOCK_BUILD" --target clock-direct-buffer -j2
python3 tools/build_dispatch.py
mkdir -p runs
out=$(mktemp -d "$PWD/runs/dispatch.XXXXXXXX")
python3 tools/dispatch.py --output "$out/study" --cpu 0
python3 tools/dispatch.py --verify "$out/study"
```

For a portable check of the saved observations, alternating order, CPU placement, load and profiler accounting, run `python3 tests/dispatch.py`. Full verification needs the local raw logs.

## Check just the two IRQ schedules

Use the same builds and environment as above. This command runs **14 fresh boots**. Each schedule has continuous and stepped SystemC controls, then direct control, cache, packet, buffer and profile boots. It skips polling, alternating pairs and background load. It cannot establish a speedup.

```sh
out=$(mktemp -d "$PWD/runs/irq-check.XXXXXXXX")
python3 tools/dispatch.py --irq-only --output "$out/study" --cpu 0
python3 tools/dispatch.py --irq-only --verify "$out/study"
python3 tests/dispatch_irq.py "$out/study"
```

The microscope uses 1 ns sync and holds across 25 µs. Sleep uses 1 µs sync and 5 ms holds across 20 ms. Each continuous control must agree with its own stepped observation, allowing the additional hold syncs. Each stepped control must also reproduce its archived hashes. Every direct run is compared byte for byte with that schedule, including the sleep recording. The same affinity checks and exclusive profile accounting apply.

The [mutation test](../tests/dispatch_irq.py) copies the study before damaging five different records. It expects rejection of an IRQ extract, UART, world recording, transfer clock and profile log. The shorter run has an `irq-summary.json` and cannot satisfy the full verifier. Use the complete experiment above for performance work.
