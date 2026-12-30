# Tern A1 · One sample behind

Open [the offline replay](evidence/stream.html) at **Read 207**. Step left to see both instruments agree, then forward twice to see the fault and recovery. Select **Full 10 s** to inspect startup or any of the other five axes.

At 1.035 s the gyro has just crossed zero. The same 13-byte SPI request succeeds in both runs. Suppressing one conversion at 1.030 s leaves a valid, coherent measurement pointing the other way.

| Read 207 | Sample | Age at boundary | Data ready | Status | Roll code | Roll rate |
|---|---|---|---|---|---|---|
| All conversions | 206 | 5 ms | Rises | 0x03 | 0x0004 | +0.06250°/s |
| Miss 206 | 205 | 10 ms | Stays low | 0x01 | 0xFFE6 | −0.40625°/s |

The **valid** bit survives a read. The **unread** bit clears when the burst completes. The previous burst acknowledged sample 205, so only valid remains set in the second run. Both streams return sample 207 on read 208. The observer derives the ages from the acquisition schedule. The [device](imu.md) exposes neither age nor sample number.

## One step at a time

The [runner](../tools/imu_stream.py) starts JSBSim and the isolated SystemC SPI bench in separate processes. The [Tern roll study](tern.md) requests 12% right roll on ticks 201 through 240. The pilot never sees the sensor. We compare every world row with a fresh uninterrupted reference.

1. The SPI bench resets and stops at 5 ms. At boundary *n* the runner requests exactly one 5 ms world step. It holds the new conversion until boundary *n + 1*.
2. The runner sends the previous six signed codes or an empty slot. The sequence number orders host requests and stays outside the sensor. Only the observer receives the private aircraft state.
3. The host initiator reads once even if DRDY stays low. The bench advances to the next boundary and returns the events. The runner verifies the whole window before requesting another step. A missing reply stops the run.
4. Read 1 returns invalid zeros. Read 2 carries sample 1. Read 2,000 carries sample 1,999. The last window drains for 10 µs and stops at 10.000010 s. Sample 2,000 is still pending.

| Offset from the 5 ms boundary | Event |
|---|---|
| 0 ns | A new conversion, if present, raises DRDY |
| 1,000 ns | Host starts a fixed request |
| 1,020 ns | Chip select asserts |
| 1,100 ns | First rising edge at 25 MHz, with a 100 ns gap between bytes |
| 6,490 ns | Last SPI_RX response on AXI-Lite |
| 6,510 ns | Chip select releases and any asserted DRDY clears |
| 6,550 ns | Host checks the ready level |

Each ten-second run checks 208,000 serial sampling edges and 26,000 AXI read responses against the expected bits, bytes and times. The two fresh runs of each case agreed byte for byte on world and event traces. The world also matched across cases. Only read 207 changed. The replay stores the measured words, that single replacement and trace hashes. Raw logs remain local.

## Where the time went

The continuous reference clocks the stock SPI controller at 100 MHz. The accelerated run clocks 800 cycles at the start of each slot, then checks reset, AXI activity, controller status, pins, ready, device state and timers before suspending the clock for 4,992 µs. SystemC still advances to the scheduled boundary. This shortcut depends on the isolated fixture and its fixed stimulus.

During development, continuous and accelerated clocks produced byte-identical world and event traces for 210 steps including the missed conversion and recovery. Each paired study also repeats a six-step comparison with noise, drift and a missed conversion. The 2,000-step recordings used the accelerated clock only.

| Trial | Sum of step times | Median step | p99 step |
|---|---:|---:|---:|
| Clean A | 4.906 s | 2.035 ms | 7.216 ms |
| Clean B | 5.103 s | 2.048 ms | 7.661 ms |
| Miss 206 A | 5.063 s | 2.012 ms | 8.158 ms |
| Miss 206 B | 4.281 s | 1.923 ms | 5.765 ms |

Cloud Xeon Platinum 8573C, four CPU quota, no affinity or load control. Monotonic time covers each step request through event verification, including process communication, conversion and logging. Setup, reference flights and teardown are excluded. **All four p99 values exceed 5 ms.** The simulated SPI schedule is fixed. These host timings establish no flight deadline. No ARM guest, interrupt handler or flight controller ran here.

## Reproduce

Use the [pinned lab](board-investigation.md) and configured board build. The default paths are `build/cloud-board` and `build/zedboard`. Rechecking saved logs needs only the [portable world build](CLOUD.md).

```bash
cmake --build build/cloud-board -j2
mkdir -p runs
out=$(mktemp -d runs/imu-stream.XXXXXXXX)
python3 tools/imu_stream.py --output "$out/study"
python3 tools/imu_stream.py --build build/cloud --verify "$out/study"
ctest --test-dir build/cloud-board -R '^(board\.imu-stream|imu\.stream)$' --no-tests=error --output-on-failure
```

Open `$out/study/stream.html`. The offline check recomputes the expected words from fresh world runs, checks each event and hash, then reconstructs the report. To repeat the longer clock control separately, use fresh directories under the same output root.

```bash
for clock in full park; do
    python3 tools/imu_stream.py --ticks 210 --clock "$clock" --miss 206 --output "$out/$clock"
done
cmp "$out/full/private.csv" "$out/park/private.csv"
cmp "$out/full/events.log" "$out/park/events.log"
```

For a single custom run, `--ticks` accepts 1 through 2,000. `--miss` selects the acquisition to suppress. Choose a tick before the last read. Optional `--noise` adds a deterministic perturbation in [−2, +2) counts per axis using the seed (default 26061948), tick and axis. Optional `--drift` adds 0.05°/s of roll bias per elapsed second. Both apply before quantization and are off in the ten-second comparison. They are synthetic test inputs.
