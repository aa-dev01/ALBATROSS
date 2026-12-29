# Running the FPGA diagnostic inside QEMU

**28 December 2026 · ALBATROSS timing study**

Open the [timing comparison](evidence/direct.html). Switch between continuous execution, stepped execution and the loaded repeat. Move the slider to inspect any pair of consecutive world acknowledgements. Run `./fly --replay runs/direct-200/compute/stepped/world.alb` to fly from the measured recording. The same bytes ship with `./fly lockstep`.

The direct path reduced a one-second compute replay from **49.643 s to 3.196 s**. It still took **25.57 ms at p99** between 5 ms world boundaries. The guest ran an existing NOP and branch loop with the peripheral held in reset. In a separate test with active RTL and 666,656 register transactions, 20 ms of simulation took 830 ms. No flight budget follows from either result.

## Comparing like with like

The [runner](../tools/accelerate.py) audits the [SystemC capture](evidence/lockstep.json) before starting a fresh set of cold boots. Each of the 12 direct cases must match the corresponding original. The recorded pilot commands drive JSBSim. The board and world exchange only sequence numbers and time. No flight software or aircraft protocol is involved.

| Fixture | Stepped reference | Stepped direct | Speedup | Loaded reference | Loaded direct | Speedup |
|---|---:|---:|---:|---:|---:|---:|
| Interrupts, 1 ns holds | 0.728 s | 0.268 s | 2.72× | 1.013 s | 0.543 s | 1.87× |
| Interrupts then sleep | 1.357 s | 0.356 s | 3.81× | 2.413 s | 0.656 s | 3.68× |
| Register polling | 9.010 s | 0.830 s | 10.86× | 14.117 s | 2.000 s | 7.06× |
| Compute | 49.643 s | 3.196 s | 15.53× | 92.637 s | 6.257 s | 14.80× |

Ratios use unrounded host times from just before board launch through clean exit and recording save where applicable. World startup precedes this timer. The [earlier table](lockstep.md) uses the narrower worker timer. The two batches ran at different times on the same laptop with one sample per cell. Eight arithmetic workers raised host busy time from 10.1% to 60.0% in the direct batch. The retained reference measured 8.9% and 58.4%. Load, scheduling, CPU frequency and temperature can change the ratios.

| One billion modeled instructions | Stepped | Loaded |
|---|---:|---:|
| Instructions per wall second, launch through exit | 312.85 million | 159.82 million |
| Speed relative to real time, launch through exit | 0.313× | 0.160× |
| First acknowledgement including board launch | 53.26 ms | 56.03 ms |
| Median of 199 subsequent intervals | 15.12 ms | 32.34 ms |
| Nearest-rank p99 | 25.57 ms | 36.63 ms |

Both compute runs missed the 1.00× and 5 ms targets. The [separate blocking echo](evidence/level0-after-direct.json) passed again with two identical 12,000-step traces, including its loaded repeat. This study leaves the agreed Level 0 verdict and later level criteria unchanged.

## Where the time went

Two additional uninterrupted polling boots measured the elapsed host time inside the GP0 callback and between consecutive callbacks. The [instrument](../board/clock/profile.hpp) excludes the first dispatch and final exit from the gap average. All transfer records matched the uninterrupted polling reference.

| Mean per observation | SystemC | Direct |
|---|---:|---:|
| Within callback, 666,656 transfers | 4.578 µs | 0.659 µs |
| Between callbacks, 666,655 gaps | 7.435 µs | 0.545 µs |

Service includes clock alignment, model evaluation and bookkeeping. The SystemC callback also settles kernel updates. Gaps include guest execution, scheduling, transport and dispatch. The clocks used to collect these measurements have overhead. A gap cannot be interpreted as socket latency alone.

Two more boots isolated clock costs on the **reset-only** instruction loop.

- With every 100 MHz clock transition evaluated, the direct driver took 10.792 s. With repeated transitions in reset collapsed, it took 3.196 s. Both retained all one million synchronization records.
- Widening the timer interval from 1 µs to 5 ms reduced that count to 200 and took 1.564 s. This control deliberately changes the synchronization trace. It retained every world boundary, instruction count, reset, pin observation and flight frame. The verifier requires zero transactions and interrupts. This timer change is excluded from all 12 comparisons above. A wider interval can change a live interrupt, as the [clock study](clock.md) demonstrated.

## What is preserved

The [private emulator patch](../board/clock/direct.patch) calls a [single-process host driver](../board/clock/direct.cpp) under QEMU's global lock. The driver loads the same compiled lab RTL via its existing model ABI. It drives AXI inputs, samples pre-edge channel handshakes, and returns data only on a real model response. It keeps both clock transitions after reset release, including periods when the CPU sleeps. The pinned diagnostic asynchronously resets every register. While reset is asserted with no bus master, the driver can restore just the clock phase at the next observation. This optimization depends on that fixture.

QEMU retains its CPU, interrupt controller, wait accounting and boundary checks. A partial transaction remains blocked until the coordinator receives a matching world acknowledgement. The original socket and SystemC route remains the default. The direct driver supports one in-order GP0 master, the diagnostic address range, one reset release and one IRQ line. It cannot replace the general lab platform. A transaction spanning the final stop is rejected.

The audit checks every bus segment, synchronization and completion timestamp, raw UART, IRQ receipt and entry record, boundary and pin count, terminal instruction and wait totals, and recorded world bytes. The 25,000 one-nanosecond holds include all 152 reads and 32 writes between acceptance and response. The live tests also inject stale releases, shift interrupt timing, corrupt evidence and attempt to stop midway through a read. These checks cover observed behavior on these workloads. They establish no equivalence guarantee for other hardware or firmware.

## Reproduce

After the [native build](../README.md#build), use the two isolated emulator caches. The sibling lab stays read-only. The installed lab QEMU remains untouched.

```bash
./tools/build-clock.sh
./tools/build-clock.sh --direct
cmake --build build/native -j4
ctest --test-dir build/native --output-on-failure
ref=runs/lockstep-200
out="runs/direct-$(date +%s)"
python3 tools/accelerate.py --reference "$ref" --output "$out" --report "$out/report.html"
./fly --replay "$out/compute/stepped/world.alb"
```

For a new checkout first generate a local reference using `python3 tools/lockstep.py --output "$ref"`. Both paths must use the same world, model, diagnostic firmware, DTBs, spin ELF and pilot tape. The runner refuses an existing output directory. Reserve roughly 750 MB for the two sets of raw captures. The loaded runs use half of the available logical CPUs.

Recheck the retained captures without booting an emulator or launching load workers.

```bash
python3 tools/accelerate.py --reference runs/lockstep-200 --verify runs/direct-200
```

The [summary and hashes](evidence/direct.json) correspond to the retained raw directories in this workspace. The interactive report is self-contained. Raw captures and emulator binaries stay outside Git.
