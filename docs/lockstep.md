# One world step per board hold

**28 December 2026 · ALBATROSS timing experiment**

The virtual Cortex-A9, the 100 MHz FPGA model and JSBSim now share a sequence of 5 ms boundaries. The same QEMU and SystemC processes stay alive throughout each run. A paused transaction keeps its address, data and position in the AXI handshake.

Run `./fly lockstep` from the ALBATROSS directory. This opens the [one-second recording](evidence/lockstep.alb) in the flight deck. Press **Space** to play, pause and use **comma / period** to step, or choose **Take control** to branch. Playback uses the saved recording. To run the live timing experiment use the commands below.

The board runs existing lab diagnostics. The aircraft flies from recorded pilot inputs. Only the tick number and simulated timestamp pass to the world process. The guest receives no aircraft truth or sensor packet and commands no surfaces. The experiment leaves flight C, VHDL and the aircraft interface to Abdullah.

An additional hold can also change an interrupt. [Compare 8 and 10 ns grids](irq-holds.md) before generalizing these results to a new schedule.

## Catch an unfinished read

In the [scope](evidence/lockstep.html), select **5 ms windows**. By 10 ms the FPGA has accepted 333,322 read addresses and returned 333,321 results. A single earlier write makes the outstanding access transaction **333,323**.

| Event | Virtual time | Observation |
|---|---:|---|
| ARM starts the read | 9,999,993 ns | GP0 address `0x43c00028` |
| The kernel settles and QEMU confirms | 10,000,000 ns | 4,333,516 instructions plus 5,666,484 ns in AXI waits |
| JSBSim completes tick 2 | 10,000,000 ns | Both board processes are still held |
| Original read completes | 10,000,010 ns | Data 0, success, no repeated address |
| Next request starts | 10,000,023 ns | The guest has resumed |

The driver charged 7 ns of the 17 ns wait before the hold. The remaining 10 ns were charged on completion. Every one of the 666,656 transactions in this 20 ms boot matched the uninterrupted run, down to start time, completion, direction, size, address, data and status.

### Can it also preserve a write?

A separate 25 µs experiment stopped at every integer nanosecond. Use **AXI transfers** to inspect write #8. At 527 ns the CPU issued the write. At 530 ns the FPGA accepted the address and data. By 550 ns the write response completed. The CPU remained at instruction 418 throughout the transfer. Read #9 returned the written word `0xa55a00a5`. The automated test deliberately holds the board for 25 ms of host time after acceptance. It also checks that a stale release at that point terminates the run.

Every one of the 152 reads and 32 writes was observed after acceptance and before response. The scope reconstructs cumulative handshake counts from samples at rising edges. It does not infer raw VALID or READY waveforms between samples. These nanosecond holds exercise the bus alone. The 200 Hz world advances only on the separate 5 ms runs.

## What was measured

Each row used three independent cold boots. The first ran uninterrupted with the same pin monitor. The second stepped at the selected boundaries. The third repeated the stepped run with eight host arithmetic workers. Measured host busy fractions for the batches were 8.2%, 8.9% and 58.4%. There is one sample per cell.

| Fixture | Time simulated | Continuous wall | Stepped wall | Loaded wall |
|---|---:|---:|---:|---:|
| Interrupts with 1 ns holds | 25 µs | 0.381 s | 0.695 s | 0.967 s |
| Interrupts followed by sleep | 20 ms | 1.308 s | 1.326 s | 2.366 s |
| Repeated register reads | 20 ms | 8.836 s | 8.975 s | 14.075 s |
| NOP and branch loop | 1 s | 49.171 s | 49.608 s | 92.593 s |

The final row ran **one billion** modeled ARM instructions. Both stepped runs produced 200 flight frames identical to the validated source prefix and to each other. The instruction loop has no GP0 traffic and leaves the continuously clocked peripheral in reset. The polling and interrupt fixtures exercise the live peripheral separately.

| Compute metric | Stepped | Loaded |
|---|---:|---:|
| Guest instructions per wall second | 20,158,159 | 10,799,989 |
| Speed relative to real time | 0.02016× | 0.01080× |
| Median time between releases | 246.87 ms | 461.87 ms |
| p99 time between releases | 282.17 ms | 533.26 ms |

Wall time in the first table is measured inside the SystemC worker after platform creation, through the final world release. It includes clock evaluation, logging, synchronization, remaining startup handshake and world waits. The host timer also records times from launch to each world acknowledgement. Median and nearest-rank p99 use the 199 consecutive differences so startup stays separate. The first acknowledgement took 298.14 ms and 508.88 ms respectively. The 1.00× and 5 ms performance targets remain out of reach here. This is a timing study, with no new level acceptance test.

## Protocol and checks

1. The [runner](../tools/clock_study.py) starts a paused single A9 and confirms zero instructions. The [private emulator](../board/clock/windows.patch) shortens the next timer only when needed to reach a world boundary. A shorter sync preserves the following periodic deadline.
2. The [SystemC owner](../board/clock/entry.cpp) stops kernel advancement at the boundary, drains same-time updates and sends a numbered reverse SYNC on the ordered Remote-Port stream. QEMU verifies the time and sequence while the original request is outstanding. An in-progress wait advances the virtual clock without adding guest instructions. The original bus or sync reply stays blocked.
3. The worker sends `WINDOW` over a local sequenced-packet socket. The [coordinator](../tools/lockstep.py) checks the sequence and timestamp, sends `STEP` to the [world](../world/main.cpp) and waits for matching `DONE`. The world advances a fresh JSBSim instance using only the source seed and recorded inputs and verifies the entire encoded frame. A matching `RESUME` lets the worker continue. The world saves the prefix only after clean paired exit and `SAVE`.
4. The verifier reconstructs each outstanding transfer, cumulative waits and channel counts. It checks every original sync and allows additional syncs only at world boundaries. The uninterrupted, stepped and loaded runs must agree on bus and IRQ observations, UART, instruction totals, idle time and waits. Both stepped runs also have to agree on all holds and clock records. Host timings are kept separately.

**An extra sync can change an interrupt.** A negative control inserts 10 ns holds into a boot using a 1,000 ns interval. The guest still prints PASS. The trace verifier detects the earlier observable interrupt. Each new schedule needs its own uninterrupted reference. The [prior clock study](clock.md) explains why.

## Reproduce

After the [native build](../README.md#build), build the optional private QEMU. The existing lab installation stays unchanged. Ordinary CTest runs use no synthetic load.

```bash
./tools/build-clock.sh
cmake --build build/native -j4
ctest --test-dir build/native --output-on-failure -R 'board.lockstep|world.tapes'
out="runs/lockstep-$(date +%s)"
python3 tools/lockstep.py --output "$out"
python3 tools/lockstep.py --verify "$out"
./fly --replay "$out/compute/stepped/world.alb"
```

The default study needs roughly 270 MB of logs and several minutes on this laptop. The loaded batch uses half the available logical CPUs. Use `--steps 4` for a shorter compute run or `--tape PATH` for your own validated recording. The tape must cover at least four steps and the requested compute length. Compute supports 1 through 200 steps. The other three workloads retain their fixed lengths. The runner refuses an existing output directory and writes a standalone `scope.html` on success.

The [summary and file hashes](evidence/lockstep.json) refer to `runs/lockstep-200/` in this workspace. Recheck that capture without running the emulator using `python3 tools/lockstep.py --verify runs/lockstep-200`. The full raw directory is ignored by Git. The [Level 0 regression](evidence/level0-after-lockstep.json) covers the separate blocking echo.

## Remaining limits

The live pause preserves one in-order GP0 transaction in memory. An intermediate hold can split a transfer. The final stop still requires a settled boundary and rejects a transfer crossing the end of the run. There is no snapshot restore after killing the processes, no DMA or second master, and no evidence yet for real flight-computer throughput. The [direct RTL study](direct.md) uses these captures as the reference for a faster host driver and measures clock evaluation, GP0 service and the gap between requests.
