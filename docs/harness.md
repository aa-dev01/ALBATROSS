# Tern A1 · One microsecond late

Open [the offline replay](evidence/harness.html) at tick **207**. Keep **+1 µs** selected. Change **Next 5 ms boundary** to **At falling edge**. The gyro changes from −0.171875 to +0.062500°/s. Now choose **Omit pulse**. Both timing models report −0.656250°/s.

The replay separates two experiments. The first flies Tern with recorded pulses. The second times four sizes of register read on the stock Virtual ZedBoard I²C controller. No aircraft firmware or new RTL runs in either experiment.

## Agreed wiring direction

Abdullah owns the PL that reads the instruments and drives the outputs, and the ARM software. ALBATROSS supplies the transducers, line models, mechanical response and private observer. These are logical signals. See the [approved simulation contract](first-breath.md) for addresses and failure handling. Electrical levels, pins, parts and physical tolerances remain open.

| Connection | Direction at the PL | Agreed use | Evidence today |
|---|---|---|---|
| Dedicated SPI and DRDY | SCLK, CS_n, MOSI out, MISO and DRDY in | One coherent six-axis IMU burst | [Live isolated SPI bench](imu-stream.md). Ready is a separate observed level. PL routing remains open. |
| One shared I²C bus | Open-drain SCL and SDA | Pitot differential, static pressure, compass and battery voltage/current | The [four-device bench](shared.md) checks all four sensors on the same simulated lines. |
| GNSS serial | Receive | Position and velocity | [Timed serial bursts](gnss.md) on an isolated signal. No board UART. |
| Shaft pulse | Input | Rotation separate from battery data | [Active-high pulses](shaft.md) on an isolated signal. No PL capture. |
| Five independent pulse outputs | Output | Elevator, left and right ailerons, rudder and motor | Synthetic recorded pulses and rate-limited motion. No board-generated pulses. |

The [instrument table](avionics.md#one-page-interface-proposal) defines provisional frames, units, widths, clipping and conversion delays. It predates the separation of shaft pulses from the battery monitor. Here only voltage and current enter the battery comparison. The simulator retains all timing labels, source rows, fault choices, actual surface travel and aircraft state privately.

## Why the sign changed

The [stimulus](../tools/harness.py) starts airborne with centred surfaces and 30% motor request. Each of the 499 frames has a nominal falling edge on a multiple of 20 ms. A 1,500 µs pulse centres a surface. A 1,000 to 2,000 µs motor pulse spans zero to full request. From frames 50 through 59, both aileron pulses are 1,560 µs wide for the same 12% roll input as the [reference flight](tern.md). Only frame 50 on the right can move or disappear. Moving both edges preserves width.

The [bench](../dynamics/tern/bench.cpp) reads the entire tape before flight. In each 5 ms interval it moves each actuator toward its old target until a pulse finishes, then toward its new target for the remaining time. An edge exactly at the start applies immediately. An edge at the end belongs to the next interval. The comparison rounds each edge up to a world boundary. A missing pulse leaves the previous target in force until the next complete pulse. The decoder rejects overlapping pulses, multiple updates in one interval, impossible widths and gaps beyond 45 ms. The [combined receiver](rig.md#motor-interlock) separately tests longer gaps, timeout and restart.

| Channel | Positive request | Maximum travel | Speed limit |
|---|---|---:|---:|
| Elevator | Nose up | ±20° | 60°/s |
| Left aileron | Trailing edge down | ±18° | 54°/s |
| Right aileron | Trailing edge up | ±18° | 54°/s |
| Rudder | Nose right | ±25° | 62.5°/s |
| Motor | More power | 0 to 900 W model input | 1.25 full ranges/s |

A right pulse ending at 1.000001 s leaves 4,999 µs of travel before tick 201. At 54°/s that gives **0.269946°**. Rounding the arrival to 1.005 s gives **zero** travel that step. The discrepancy comes from the simulated scheduling rule. JSBSim still advances in 5 ms steps using end-of-interval positions. The experiment resolves actuator travel within the interval, without resolving aerodynamic forces at microsecond precision.

| First right pulse | Right angle at tick 207 | Gyro code at tick 207 | First differing IMU conversion available |
|---|---:|---:|---|
| On time | −1.890000° | +4 | None |
| 1 µs late, rounded | −1.620000° | −11 | 1.015 s |
| 1 µs late, motion from edge | −1.889946° | +4 | None in 10 s |
| Omitted, either model | −0.810000° | −42 | 1.015 s |

The gyro samples at tick 206 and publishes at tick 207. Here the values come from the simulated transducer before SPI transfer. In the [earlier missed conversion](imu-stream.md), the actual trajectory stayed the same and a stale reading changed sign. Here the motion itself changes. Omitting the pulse first changes a compass code at 1.050 s, GNSS at 1.720 s, pitot at 1.920 s and static pressure at 2.250 s. The nominal pack voltage and current stay equal.

**Aerodynamic limit.** The [Tern XML](../dynamics/tern/Tern.xml) uses one aileron command, with the left position driving roll and adverse yaw. We preserve both mechanical positions and feed the model half the difference of the signed angles, normalized by 18°. The mirrored mount makes this the average of the two actuator requests after rate limiting. This preserves the symmetric reference exactly. Unequal lift, drag and pitching effects of simultaneous same-direction travel need independent aerodynamic data. No claim about physical jam behaviour follows.

## Four reads on the stock controller

Select **I²C timing** in the replay. The [SystemC probe](../board/i2c_timing.cpp) drives fixed AXI-Lite requests through the pinned lab's bridge, [controller](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/blob/141b98a1194f454abf54e057d19d16ea11561d5f/designs/i2c/lab_i2c.vhd) and stock register device. Each read writes a register pointer, repeats START and reads a burst. The same test device at 7-bit address 0x52 supplies all four payloads. We proposed one status byte plus the measurement bytes for sizing only.

| Payload | [400 kHz, reset timeout](evidence/i2c/fast.csv) | [100 kHz, extended timeout](evidence/i2c/extended.csv) |
|---|---:|---:|
| Pitot · 3 B | 145.88 µs | 580.88 µs |
| Static · 4 B | 168.49 µs | 670.99 µs |
| Compass · 7 B | 236.32 µs | 941.32 µs |
| Battery · 5 B | 191.10 µs | 761.10 µs |
| All four with gaps | **741.97 µs** | **2,954.47 µs** |

Each time spans the START request to the terminal STOP poll, including the host stimulus and register checks in between. The completed-byte counter reaches 31 including addresses and pointers. These are simulated times with a continuous 100 MHz fabric clock. ARM execution, real sensors, contention and physical rise times are outside this result.

**The [100 kHz reset control](evidence/i2c/slow.csv) completed zero bytes.** Nine clocks need 90 µs. The reset timeout is 4,096 fabric cycles or 40.96 µs per command. Four regular rises occur at 5.01, 15.01, 25.01 and 35.01 µs after requesting the address write. At 40.98 µs SCL rises again as the controller releases the line on timeout. Counting that release as another regular clock would hide the failure. The failed status arrives 51.13 µs after the initial START request. Extending only the timeout to 16,384 cycles lets all four reads finish. The observed dividers were 499 and 124 for 100 and 400 kHz respectively. Device clock stretching can consume additional time.

CSV rows record request and terminal poll times in picoseconds, command, status, error, completed bytes, packed SDA observations in time order, rise count and the space-separated SCL rise times for byte commands. The ninth bit includes ACK or NACK. The live test also checks the received bytes against the device and the resolved lines after STOP.

## Remaining signals and review

- **GNSS.** The [serial replay](gnss.md) exercises the proposed format. First provisional fix at 320 ms. A candidate 24-byte message carrying 18 measurement bytes and six framing and status bytes takes another 2.083 ms at 115200 baud, 8N1. An incomplete frame must stay distinguishable from a complete fix. Datum, framing, validity, loss and restart need a receiver choice.
- **Shaft.** Start at zero phase and 5,200 rpm. Average adjacent rpm values, accumulate turns and interpolate each integer crossing. One pulse per turn gives 987 estimated rises per ten-second flight. The omitted right aileron pulse case shifts corresponding edges by up to 496.455 µs. Rounding the synthetic times to nanoseconds does not establish physical precision. The [shaft replay](shaft.md) adds pulse width, omissions and two indistinguishable quiet inputs. Electrical polarity, pulse count and stopped-shaft detection remain open.
- **Air data and power.** The [400 kHz pressure study](pressure.md) covers the conversion latch, startup without data, NACK, a held line and recovery. The [four-device study](shared.md) adds the compass and battery monitor to that bus. Preserve the last settled boundary and any unfinished bus transaction on a halt. Never supply a synthetic board response.
- **Outputs.** This original airborne test bypasses startup. The [receiver tests](../tests/outputs.cpp) now exercise disabled startup, reset, malformed widths, the 45 ms deadline and explicit re-enable. Aircraft integration remains open.

## Reproduce

After [portable setup](CLOUD.md), use a fresh output directory. The offline run audits all three archived bus traces and generates eight pairs of Tern flights. It keeps raw inputs, decoded targets, private rows and shaft times under the selected output directory.

```bash
mkdir -p runs
out=$(mktemp -d runs/harness.XXXXXXXX)
python3 tools/harness.py --build build/cloud --output "$out/offline"
ctest --test-dir build/cloud -R '^dynamics\.harness$' --no-tests=error --output-on-failure
```

Open `$out/offline/harness.html`. With the [pinned lab](board-investigation.md) and configured board build, capture two fresh processes per bus setting. The expected timeout produces an I²C error diagnostic in the slow control.

```bash
cmake --build build/cloud-board -j2
python3 tools/harness.py --build build/cloud-board --lab-build build/zedboard --output "$out/live"
ctest --test-dir build/cloud-board -R '^board\.i2c-' --no-tests=error --output-on-failure
diff -qr "$out/offline" "$out/live"
```
