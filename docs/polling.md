# Inside the 10 ms hold

Open [the polling scope](evidence/poll-scope.html). The slider moves in nanoseconds. At **10 ms**, move ten clicks to the right. The FPGA has already accepted the address and the read now returns. Press **At hold** to go back. Switch between 5, 10, 15 and 20 ms to select the matching recorded Cub frame. The requested replay speed and the measured host pace have separate readouts.

## What happened to read 333,323

| Time | Recorded event |
|---:|---|
| 9,999,990 ns | 333,321 read addresses and 333,321 replies. One earlier write. |
| 9,999,993 ns | GP0 request at `0x43c00028`. |
| 10,000,000 ns | Address count increases to 333,322, with 333,321 replies. The world completes frame 2 while the board waits. |
| 10,000,010 ns | Reply count reaches 333,322. Data is zero. |

The CPU spent 7 ns of the 17 ns bus wait before the hold. It reached 4,333,516 instructions plus 5,666,484 ns in AXI waits at the boundary. All three instrumented paths captured the same 25 rising edges near the four holds. Each dot is derived from the GP0 log or cumulative handshakes. The report shows only the four 5 ms frames recorded during this boot. The aircraft advances from the existing pilot tape, with no board sensor or control traffic.

## Sharing a logical CPU

The SystemC worker often waits for QEMU and vice versa. We used Linux `taskset` to place both processes and their threads on logical CPU 0. JSBSim, the coordinator and load workers retained their original affinity. The default SystemC and direct routes ran unrestricted on CPUs 0–4. This experiment uses the [same host and ARM fixtures](cpu.md#cloud-reproduction), a four-CPU quota, 1 ns per guest instruction, a 100 MHz FPGA clock and the paired 1,000 ns synchronization interval.

[Three cold boot triples](evidence/polling.json) rotated the order so each path ran first, second and third once. Each boot simulated 20 ms, 8,666,845 instructions and 666,656 transactions. The clock starts before board launch and stops after exit and recording save. The table uses unloaded medians. The loaded column is a single additional boot per path with two workers. Recorded busy fractions were 22.3–23.2% unloaded and 60.4% loaded.

| Path | Median seconds (range) | Million ARM instructions/s | Simulated speed | Median of per-boot p99, ms | Loaded seconds | Loaded p99, ms |
|---|---:|---:|---:|---:|---:|---:|
| SystemC | 50.681 (48.839–51.626) | 0.171 | 0.000395× | 14,425 | 58.088 | 15,216 |
| Shared CPU | 18.125 (17.753–19.022) | 0.478 | 0.001103× | 4,578 | 18.450 | 4,480 |
| Direct | 1.578 (1.516–1.592) | 5.493 | 0.012676× | 378 | 2.508 | 740 |

Sharing reduced median SystemC wall time by 64% on this machine. The setting remains opt-in. The initial launch is separate, so each p99 is the maximum of just three intervals. Even the direct path took hundreds of host milliseconds per 5 ms interval. Nothing here predicts real-time controller performance or a physical processor deadline.

## Where the host waited

[Instrumented repeats](evidence/poll-profile.json) used separate targets. Each path ran once without synthetic load. Times below are seconds inside the worker. The timer charges nested work to the innermost category. The scope shows every category.

| Region | SystemC | Shared CPU | Direct |
|---|---:|---:|---:|
| Total instrumented | 50.929 | 18.694 | 1.876 |
| Waiting for Remote-Port readiness | 31.684 | 3.775 | — |
| Send calls | 5.992 | 8.579 | — |
| Receive calls | 1.194 | 0.473 | — |
| Model ABI evaluation | 1.144 | 0.610 | 0.571 |
| GP0 trace rows and segment rotation | 3.141 | 1.569 | 0.359 |
| Alignment, fence and settle | 2.282 | 1.170 | 0.050 |
| Remaining dispatch and between-callback work | 1.390 | 0.278 | 0.709 |

The readiness loop ran 663,058 times by default and 228,333 times on one CPU. Elapsed time in send increased even as readiness waits fell. These timers include preemption and measurement overhead. They cannot isolate pure kernel cost or time executing the guest on a different CPU. SystemC made 5,333,315 model calls in each profile. Direct made 5,999,960. The drivers schedule combinational evaluations differently. The direct driver still evaluates both clock transitions after reset release.

The private profile build [adds timing scopes](../board/clock/profile_platform.py) to a build-tree copy of the exact pinned host source and rejects another source hash. GCC 14 diagnoses a possible uninitialized SystemC FIFO temporary in that generated translation unit. Its upstream build uses no fatal warnings. Here that one diagnostic stays visible and nonfatal only on that generated unit with GCC 14. Production builds and the sibling checkout are unchanged.

The [active RTL follow-up](host-bridge.md#active-rtl-experiment) tests link-time optimization on the same polling boot and checks two interrupt schedules.

## Reproduce

On this prepared host with both emulators, `taskset` and testing enabled, use a fresh directory. Allow roughly 1 GB of capture space plus the pilot recordings.

```bash
source .deps/zed-host/activate
export ALBATROSS_CLOCK_BUILD="$PWD/build/cloud-board" ALBATROSS_CLOCK_TIMEOUT=180
cmake --build "$ALBATROSS_CLOCK_BUILD" -j2
cmake --build "$ALBATROSS_CLOCK_BUILD" --target clock-entry-profile clock-direct-profile -j2
mkdir -p runs
out=$(mktemp -d "$PWD/runs/polling.XXXXXXXX")
python3 tools/polling.py --output "$out/repeats"
python3 tools/poll_scope.py --reference "$out/repeats" --output "$out/profiles" --report "$out/scope.html"
python3 tools/polling.py --verify "$out/repeats"
python3 tools/poll_scope.py --reference "$out/repeats" --verify "$out/profiles"
```

The first SystemC boot supplies the reference. The audit reconstructs waits and held transfers, compares the full bus, clocks, pins, IRQ, terminal totals and world bytes, and checks raw summaries on verification. Use [the inspector](clock.md#compare-saved-captures) on any two boot directories for the first changed event. The [offline tests](../tests/polling.py) also reject missing or repeated edges and inconsistent timing totals.
