# Tern A1 · Six axes, one conversion

Open [the captured IMU replay](evidence/imu.html) locally. Start with **Across update**, **Read 1**, byte **4**. The first six bits of the pitch low byte arrive before the world boundary. The last two arrive after it. The AXI read completes **130 ns after the update** and still returns **0x17**. Select **Read 2** for **0x18**.

Now select **Miss update**. Read 2 repeats the earlier sample and its status changes. This is the distinction between an old but coherent conversion and a new one. The [earlier split reading](avionics.md) shows what can happen when the two bytes are selected independently.

The [ten-second follow-up](imu-stream.md) steps the aircraft and SPI controller together. It follows 2,000 reads from power-up through a missed conversion and recovery.

## What ran

The [runner](../tools/imu.py) verifies two fresh JSBSim Tern roll recordings, applies the [instrument quantization](../tools/avionics.py) and extracts the adjacent conversions at the first positive roll-rate crossing after the pulse. Only the six signed measurement codes for each admitted conversion enter the separate test process. No position, attitude, exact time of acquisition, sequence ID, fault mask or observer history appears in the device payload.

```text
Tern roll → quantized gyro and specific force → world-side IMU plugin
                                                   │      ▲
                                              MISO │      │ CS_n, SCLK, MOSI
                                                   ▼      │
host test stimulus ⇄ AXI-Lite bridge ⇄ stock Virtual ZedBoard SPI RTL
                   │
                   └── observed SPI_RX handshakes → replay ← DRDY level
```

The [SystemC bench](../board/imu/bench.cpp) makes fixed requests through the pinned lab's AXI-Lite bridge. The existing [SPI controller](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/blob/141b98a1194f454abf54e057d19d16ea11561d5f/designs/spi/lab_spi.vhd) actually clocks the [device](../board/imu/plugin.cpp) through the lab's resolved nets. The bench reads the controller's data register and separately observes its AXI request and response handshakes. The runner reconstructs each response from eight serial samples, compares it with the bus and host return value, and verifies the entire burst against the original six codes.

The data-ready line is a separate SystemC signal. The stock SPI graph has no interrupt input. No IRQ, Pmod pin, QEMU guest, flight firmware or aircraft VHDL has been wired. This is a timed replay of two measurements from an open-loop flight. There is no feedback from the bench to the aircraft.

## Bench contract for review

The [approved simulation contract](first-breath.md#approved-simulation-contract) uses dedicated SPI, a separate ready signal and one coherent six-axis burst. The details below describe the synthetic peripheral. The stock controller runs at 100 MHz fabric clock and 25 MHz serial clock in these captures. Electrical levels, board pins and maximum supported hardware frequency remain open.

| Signal | Direction at the sensor | Behaviour |
|---|---|---|
| RESET_n | In | Active low. Forget conversions, clear ready and release MISO. The host rejects publication during reset. |
| CS_n | In | Falling edge snapshots all axes and flags. Hold low through one 13-byte transfer with SCLK idle low at entry and exit. |
| SCLK | In | Mode 0. Sample on rising edges and prepare output on falling edges. Gaps with CS_n low preserve the snapshot. |
| MOSI | In | MSB first. Command 0x80 followed by 12 ignored bytes. The bench sends zero padding. |
| MISO | Out | High impedance while deselected or reset. Return status during the command, then 12 data bytes. |
| DRDY | Out | Active high while a conversion is pending. A newer conversion arriving during a read keeps the level high. |

| Byte | Meaning | Scale |
|---|---|---|
| 0 | Status at selection | Bit 0 valid, bit 1 unread, bit 2 overlap. Higher bits zero. |
| 1–6 | Body angular rates X, Y, Z in forward/right/down axes | 1/64 °/s per count |
| 7–12 | Body specific force X, Y, Z in the same axes | 1/256 m/s² per count |

Axis words are signed 16-bit two's complement, high byte first. The provisional rates span −512 through +511.984375 °/s and specific force spans −128 through +127.99609375 m/s². Conversion uses nearest rounding, ties to even, and saturates at the endpoints. The replay has no noise, filtering or drift. The synthetic instrument samples every 5 ms, beginning at tick 1, and publishes 5 ms later. Before first publication, status and all bytes are zero.

The [device](../board/imu/sensor.hpp) has a latest conversion and an immutable read snapshot. **Overlap** means that a conversion arrived while another was unread. It cannot count lost samples. Even an identical new six-tuple sets ready. Rising CS_n acknowledges the selected sample only after exactly 104 rising clocks, the final falling edge and a valid command. A newer conversion remains pending. With no newer conversion the valid bit stays set, unread and overlap clear, and a repeated read returns the same axes. An unsupported command returns status then zeros. A short or long read consumes nothing.

**A rising edge alone cannot count conversions.** In the crossing case DRDY never drops between the two bursts. In **Before**, the first burst finishes early and DRDY rises a second time. Compare both waveforms before deciding how the aircraft should handle the line.

### The final falling edge must be visible while selected

**Keep CS_n low through the last SCLK fall. Release it in a later settled input snapshot with SCLK still low.** After rising sample 104 the [sensor](../board/imu/sensor.hpp) remembers a high clock. Its deselect branch checks `!clock_ && !sclk` before updating anything. The prior and current clock levels must both be low. For a valid 0x80 burst with no intervening publication, these are the two possible endings.

| Settled (CS_n, SCLK) after the last sample | Result starting at status 0x03 |
|---|---|
| (0,1) → (0,0) → (1,0) | Acknowledged. DRDY drops. The next selection sees 0x01. |
| (0,1) → (1,0) | All 13 bytes can look right. MISO releases but DRDY stays high. An ordered retry still sees 0x03. If another conversion arrives first, it sees 0x07 and the newer axes. |

The [pin test](../tests/imu.cpp) checks both retry and replacement. The [stock controller monitor](../board/imu/fixture.hpp) counts 104 falls per burst and measures from the last fall to deselect. In the [boundary run](rig.md#an-exact-5-ms-tie), **2,000 of 2,000 holds were 70 ns**, seven 100 MHz cycles at this setting. That is measured simulation separation. The device requires event ordering and specifies no minimum time in ns. A same-update transition can collapse to one snapshot. Check the resolved pins when binding the reader.

## Evidence at the hold

SystemC begins at a local epoch. It runs 10 µs through reset and startup, receives sample 205, advances exactly 5 ms, then stops at local 5.010 ms. That instant corresponds to publication of sample 206 at flight time 1.035 s. The second sample is admitted before resuming the kernel, except in the missed case. At the exact tie, admission precedes the select edge at the same timestamp. The replay uses picosecond event times relative to the hold. Boot time and host scheduling do not contribute.

| Trial | First select relative to hold | Read 1 status / sample | Read 2 status / sample |
|---|---|---|---|
| Before | −6,980 ns | 03 / 205 | 03 / 206 |
| Across update | −1,980 ns | 03 / 205 | 07 / 206 |
| Exact tie | 0 ns | 07 / 206 | 01 / 206 |
| After | +1,020 ns | 07 / 206 | 01 / 206 |
| Miss update | −1,980 ns | 03 / 205 | 01 / 205 |

Read 2 always starts at +10,020 ns. The labels 205 and 206 come from comparing all six words with the known source measurements. They are private observer labels. The pulses in this short run establish the response of the simulated sensor and stock controller only. They do not measure interrupt latency, the active ARM workload or a flight deadline.

## Reproduce

The [portable build](CLOUD.md) checks the state machine and retained evidence with no lab checkout.

```bash
ctest --test-dir build/cloud -R '^imu\.' --no-tests=error --output-on-failure
```

With the [full pinned lab](board-investigation.md) and a configured headless board build, capture two fresh SystemC processes per case.

```bash
cmake --build build/cloud-board -j2
mkdir -p runs
out=$(mktemp -d runs/imu.XXXXXXXX)
python3 tools/imu.py --build build/cloud-board --lab-build build/zedboard --output "$out/report"
ctest --test-dir build/cloud-board -R '^board\.imu$' --no-tests=error --output-on-failure
```

Open `$out/report/imu.html`. Each raw CSV records local picoseconds, event name and value. For a sample event the high bit is MOSI and the low bit MISO. A select event of 1 means asserted. The boundary value records whether selection was active at the hold. Two fresh traces per case must match byte for byte. The HTML embeds the records and their hashes.

[Pin tests](../tests/imu.cpp) inject a new conversion at 208 positions, truncate each possible nonempty short frame and exercise reset, invalid commands, overlength, signed limits and repeated values. [Replay tests](../tests/imu_replay.py) reject moved edges, missing evidence and corrupted bus data, including a consistent bit flip at the pins, AXI and host. No numerical flight verdict is involved.
