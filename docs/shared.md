# Tern A1 · Four instruments, one clock

Open [the shared I²C replay](evidence/shared.html) at **read 11**. The colours mark bytes returned before and after the 2.010 s update. Select **read 15** to see all three new compass axes. Switch to **Hold 10.7 ms** to see which requests the stuck pitot blocks.

## Four independent devices

The [fixture](../board/pressure/bench.cpp) attaches four instances of the [plugin](../board/pressure/plugin.cpp) to the same resolved open-drain SCL and SDA nets of the stock Virtual ZedBoard I²C engine. Each has its own measurement, address, snapshot, and line drivers. The controller runs with a 100 MHz fabric clock and 400 kHz bus. A fixed host initiator makes 17 scheduled requests per trial. The approved [wiring](harness.md#agreed-wiring-direction) is in place for this bus. The following device contracts remain provisional.

| Device | 7-bit address | Payload after status, MSB first | Rate | Acquisition to publication |
|---|---|---|---:|---:|
| Pitot | 0x28 | Signed 16-bit differential pressure, 0.25 Pa/count | 50 Hz | 20 ms |
| Barometer | 0x76 | Unsigned 20-bit static pressure in three bytes, 0.25 Pa/count | 50 Hz | 30 ms |
| Compass | 0x1E | Forward, right and down field, three signed 16-bit words, 0.01 µT/count | 25 Hz | 10 ms |
| Battery | 0x40 | Unsigned 16-bit voltage at 1 mV/count, signed 16-bit current at 0.01 A/count | 20 Hz | 10 ms |

All four use the [pressure protocol](pressure.md#prototype-sensor-contract). Read pointer zero, repeated START, read address, validity byte and data, final NACK and STOP. Bit 0 indicates a conversion exists. At power-up the device acknowledges and returns invalid zeros. The entire result freezes on the falling edge after the read address ACK. Only quantized measurements enter each plugin. Shaft speed stays on its separate path.

The [source model](../tools/avionics.py) rotates a constant synthetic north/east/down field into the aircraft frame. The pack uses a nominal 22.2 V and draws shaft power divided by efficiency plus the hotel load. Neither field interference nor voltage sag is represented. Fixed airborne inputs repeat exactly in two fresh Tern roll flights. Local zero corresponds to 1.998 s of flight. After four startup checks the fixture preloads the latest prior measurements at local 900 µs. Subsequent publications follow the recorded schedule.

## One conversion across three axes

The pitot updates at 2.000 s. The barometer, compass and battery all publish at 2.010 s. The compass read starts 170 µs before that second update. The right-axis high byte reaches AXI 5.28 µs before publication and the low byte 17.33 µs after. The last three bytes still belong to the same earlier sample.

| Healthy request | Returned status and data | Body field in µT |
|---|---|---|
| 11 · across update | 01 00 D8 06 88 12 27 | 2.16 / 16.72 / 46.47 |
| 15 · after update | 01 00 DC 06 85 12 28 | 2.20 / 16.69 / 46.48 |

At read 13 the new battery conversion still gives 22.200 V and 14.85 A. The observer knows another conversion completed. The bytes alone cannot prove freshness. A separate [pin test](../tests/pressure.cpp) changes the battery value and covers negative current, signed field limits, overreads and invalid widths.

## What one fault costs

| Pitot condition at read 7 | Failed requests | Completed bus bytes |
|---|---|---:|
| Healthy | None | 136 |
| Silent | 7, address NACK | 130 |
| Holds SCL for 15 µs | None | 136 |
| Holds SCL for 10.7 ms | 7 through 13, timeouts | 81 |

The long hold starts after the pitot acknowledges its address. Its pointer write times out. The following six requests cannot start, including two attempts each for the compass, barometer and battery. There are no receive bytes for any failed request. The pitot releases SCL at 2.01060513 s. Reads 14 through 17 then match the healthy run on every AXI receive time and byte without a reset. Byte counts include addresses and pointers. This experiment covers a finite fault, one controller and scheduled reads. It does not measure ARM execution, permanent shorts or hardware deadlines.

## Reproduce

The [portable build](CLOUD.md) checks all embedded traces against fresh JSBSim source data. The [live test](../tests/shared.py) also runs two new processes per condition and compares the results with the retained evidence.

```bash
python3 tools/pressure.py --shared --build build/cloud --verify docs/evidence/shared.html
ctest --test-dir build/cloud -R '^(shared.replay|pressure.pins)$' --no-tests=error --output-on-failure
```

With the [pinned board build](board-investigation.md) active, generate a fresh report and retain raw logs locally.

```bash
cmake --build build/cloud-board -j2
mkdir -p runs
out=$(mktemp -d runs/shared.XXXXXXXX)
python3 tools/pressure.py --shared --output "$out/study"
cmp docs/evidence/shared.html "$out/study/shared.html"
ctest --test-dir build/cloud-board -R '^board.shared$' --no-tests=error --output-on-failure
```

Without `--shared` the [runner](../tools/pressure.py) preserves the earlier two-device study. Both paths check line transitions, clock periods, acknowledgements, conversion boundaries, receive handshakes and controller outcomes. No guest or flight-control code is involved.
