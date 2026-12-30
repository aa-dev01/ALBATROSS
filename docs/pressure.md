# Tern A1 · The borrowed clock

Open [the pressure replay](evidence/pressure.html) locally. **Read 7** starts at 2.010100 s. A fresh static pressure of **97,215.50 Pa** has been available for 100 µs. The barometer never sees its address.

1. Choose **Silent pitot**. The pitot ignores its own address on read 5. The barometer returns `01 05 EE FE` on read 7.
2. Choose **Hold 10.7 ms**. Read 7 times out with no received bytes. The controller tries to start a transfer while the clock line is low.
3. In the trace menu, choose **Clock release**. At 2.01060513 s the pitot releases the line. Step to **read 8**. A new request retrieves the fresh sample without resetting the controller.

## What ran

Two independent instances of the [pressure plugin](../board/pressure/plugin.cpp) subscribe to the same resolved open-drain SCL and SDA nets in the [pinned Virtual ZedBoard I²C engine](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/blob/141b98a1194f454abf54e057d19d16ea11561d5f/src/i2c/engine.cpp). Each has its own address, conversion, read snapshot, drivers and protocol state. Any participant can pull either line low. A pull-up restores a high level after the last participant releases it.

The [host fixture](../board/pressure/bench.cpp) makes the same 12 scheduled requests in all four cases. The stock RTL runs continuously at 100 MHz with a 400 kHz bus and a 4,096-cycle command timeout. The [earlier timing probe](harness.md#four-reads-on-the-stock-controller) used a register bank. This experiment supplies pressure conversions from the [open-loop Tern flight](tern.md). The simulator compares two uninterrupted flights and selects just six quantized codes for the bench. Aircraft truth and sample history stay in the observer.

| Pitot on read 5 | Pitot request | Barometer reads 6 and 7 | Completed bytes over all 12 requests |
|---|---|---|---:|
| Healthy | 145.92 µs, valid | Both valid | 79 |
| Silent | Address NACK at 25.21 µs | Both valid | 73 |
| Holds SCL for 15 µs | 159.54 µs, valid | Both valid | 79 |
| Holds SCL for 10.7 ms | Pointer write times out, request ends at 66.29 µs | Both time out after 41.05 µs each | 60 |

Elapsed times include fixed host register accesses through the final byte-count read. The timeout applies separately to each command. Totals include acknowledged addresses and pointers. The long hold begins **after** the pitot acknowledges its write address. That byte counts even though the rest of the request fails. Part of the short hold overlaps the normal low phase and register accesses, so it increases request time by 13.62 µs.

The timer starts on the falling edge after the address ACK at 1.99990513 s. The plugin pulls SCL low until its own timer fires. On the long hold the controller releases its drivers on timeout, yet SCL remains low. Reads 6 and 7 both fail at START. The barometer independently receives its new sample at 2.010000 s. The fixed read at 2.011000 s succeeds after release. The earlier attempts stay failed. This tests recovery after a finite fault. A persistent electrical short would need separate treatment.

## Prototype sensor contract

The [agreed connections](harness.md#agreed-wiring-direction) place both pressure devices on one bus with the compass and battery monitor. Only the pressure devices are attached here. The [follow-up](shared.md) attaches all four devices. Addresses, encoding and startup rules are synthetic choices for review.

| Property | Differential pitot | Static barometer |
|---|---|---|
| 7-bit address | 0x28 | 0x76 |
| Input | Total pressure minus static pressure | Absolute static pressure |
| Coding | Signed 16-bit, 0.25 Pa/count | Unsigned 20-bit in three bytes, 0.25 Pa/count |
| Range | −8,192 to 8,191.75 Pa | 0 to 262,143.75 Pa |
| Acquisition and delay | 50 Hz, 20 ms | 50 Hz, 30 ms |
| Read payload | Status + two bytes, MSB first | Status + three bytes, MSB first |

The [conversion model](../tools/avionics.py) rounds ties to even and clips at the field limits. The selected conversions are all in range. The [device](../board/pressure/sensor.hpp) answers a write of pointer zero, followed by repeated START and its read address. The read address alone also selects the sole measurement. Status bit 0 means a conversion exists. Startup returns zero status and zero data. Reading preserves validity. There is no freshness flag. An unsupported pointer is rejected. Extra bytes read as 0xFF. The controller ends each burst with NACK and STOP.

The falling edge at the end of the read-address acknowledgement freezes status and data. A later publication changes only the next snapshot. Two real byte rollovers make this visible.

| Request | Publication during transfer | Earlier code | New code | Final byte observed on AXI |
|---|---|---|---|---|
| 5, healthy pitot | 2.000000 s | 03 FF | 04 02 | FF at +22.11 µs |
| 11, static pressure | 2.030000 s | 05 EE FE | 05 EF 00 | FE at +21.72 µs |

For example, mixing the earlier pitot high byte with the new low byte would yield `03 02`, or 192.50 Pa. The complete readings are 255.75 and 256.50 Pa. The [negative test](../tests/pressure_replay.py) replaces the low byte in the pin, AXI and host records together and still rejects the result.

**Scope.** The fixture starts at local zero corresponding to 1.998 s of flight. Reads 1 and 2 test empty devices. At local 500 µs the observer loads the latest earlier conversions from flight tick 392. Subsequent publications follow the recorded schedule at 2.000, 2.010, 2.020 and 2.030 s. This is a replay window with accelerated initialization. The faults affect the bus only. Plumbing, electrical rise times, actual sensor boot times, ARM execution and flight deadlines are outside the experiment.

## Reproduce

After [portable setup](CLOUD.md), verify all four embedded event streams against fresh Tern flights. The [pin tests](../tests/pressure.cpp) also move a publication through 56 data-bit positions and exercise invalid pointers, signed limits, startup, reset, short and excess reads.

```bash
python3 tools/pressure.py --build build/cloud --verify docs/evidence/pressure.html
ctest --test-dir build/cloud -R '^pressure\.' --no-tests=error --output-on-failure
```

For fresh pin captures activate the [board build environment](board-investigation.md) and use a new directory.

```bash
cmake --build build/cloud-board -j2
mkdir -p runs
out=$(mktemp -d runs/pressure.XXXXXXXX)
python3 tools/pressure.py --output "$out/study"
cmp docs/evidence/pressure.html "$out/study/pressure.html"
ctest --test-dir build/cloud-board -R '^board\.pressure$' --no-tests=error --output-on-failure
```

The [runner](../tools/pressure.py) requires byte-identical CSVs from two fresh processes per case. CSV timestamps are local picoseconds. Each `wire` value packs SCL in bit 1 and SDA in bit 0. Values at the same time retain SystemC event order. The auditor checks serial bits, acknowledgements, clock periods, the held line, command status, completed bytes, AXI receive handshakes and the returned values. The standalone replay preserves events in integer nanoseconds and the original CSV hashes. Expected NACK and timeout diagnostics stay in the local stderr logs.
