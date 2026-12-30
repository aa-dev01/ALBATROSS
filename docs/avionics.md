# Tern A1 · The split reading

Open [avionics.html](evidence/avionics.html) locally. It works offline as a single file. Press **Hold both bytes**. The roll rate changes from **−3.93750°/s** to **−0.40625°/s**. Nothing in the flight moved.

The [Tern A1](tern.md) is responding to the same recorded aileron pulse in both cases. This is a deliberately vulnerable instrument model beside a control. The timings and encodings are experiments for the design review. No ZedBoard or commercial sensor produced this fault.

The follow-up [six-axis IMU bench](imu.md) exercises the actual simulated SPI controller. It latches the whole conversion at chip select. The two-byte experiment below remains a separate counterexample.

## A read across the world boundary

The pilot requests 12% right roll at 1 s. The aircraft is still rolling slightly left. The rate changes sign between the next two samples shown below. One count is 1/64 °/s, stored as a signed 16-bit integer.

| Source tick | Acquired | Available | Word | Roll rate |
|---|---|---|---|---|
| 205 | 1.025 s | 1.030 s | FF E6 | −0.40625°/s |
| 206 | 1.030 s | 1.035 s | 00 04 | +0.06250°/s |

The hypothetical SPI transaction clocks one command byte and two data bytes at 1 MHz. At the start of each data byte the vulnerable device consults its current sample. The comparison device takes both bytes from the sample current at the start of the first data byte.

```text
time relative to publication of #206

  −12 µs            −4 µs      0       +4 µs             +12 µs
     ├──── command ────┼────── HIGH ──────┼────── LOW ───────┤
                       │       ↑          │
   one lookup per byte FF      │          04      FF04 = −252
   one held sample     FF      │          E6      FFE6 =  −26
                               │
                    world boundary at 1.035 s
```

The timing slider selects seven cases. A publication wins an exact tie in this experiment. Start at −16.01 µs and both bytes come from #205. Move forward 10 ns and the low byte switches to #206. The vulnerable interval is **[−16, −8) µs**. At −8 µs even the high byte sees #206. The width of this interval alone cannot tell us how often the read fails. The actual clock phase and transaction gaps matter.

Select **25 MHz · lab trace**. The first three bytes in the [stock SPI capture](evidence/tern-spi.log) took 320 ns each with two 100 ns gaps. The lab sets busy 60 ns after chip select. Time zero for each transfer here is the start of its command byte. With the same two Tern samples and the captured byte spacing, the vulnerable interval becomes **[−840, −420) ns** relative to the update. A faster clock shrinks the window. Holding the sample eliminates it in both sweeps.

Only the byte timing is borrowed. The lab ran its stock SPI memory test. ALBATROSS moved a three-byte read across a simulated gyro publication offline. We have no evidence of a torn read in the lab hardware model.

Press **Miss update**. The last complete word is still readable. At the boundary the IMU acquisition age jumps from 5 to 10 ms. Click **GNSS** to see a legitimate fix already 235 ms old. A coherent word, a fresh conversion and a recent read are three separate facts. The ages here belong to the observer.

## One-page interface proposal

**Update.** Abdullah chose this [wiring direction](harness.md#agreed-wiring-direction), including the compass on shared I²C, separate shaft pulses and two independently driven ailerons. The [pressure bench](pressure.md) now connects both pressure instruments to the same simulated clock and data lines. The table below describes the original conversion study. Device-specific details remain provisional.

Abdullah would own the programmable logic that reads devices, the ARM software and the flight decisions. ALBATROSS would own the simulated transducers, line behaviour, mechanics and private evidence. The proposal keeps the IMU on a dedicated path so a stuck pressure device can be investigated independently.

```text
     Tern environment          candidate pins            Virtual ZedBoard
   ┌─────────────────┐                                ┌───────────────────┐
   │ IMU             │◀── SPI clock, select, MOSI ───│                   │
   │                 │─── MISO, data ready ─────────▶│                   │
   │ air data, field │◀── I²C clock and data ───────▶│ PL             PS │
   │ pack monitor    │                               │    ◀── AXI ──▶    │
   │ GNSS            │─── serial data ──────────────▶│ VHDL       flight C│
   │ tachometer      │─── shaft pulses ─────────────▶│                   │
   │ surfaces, ESC   │◀── five pulse outputs ────────│                   │
   └─────────────────┘                               └───────────────────┘
         │                                               │
         └── physical history ──▶ observer ◀── observed edges
```

The [offline prototype](../tools/avionics.py) uses these working assumptions. Conversion begins on the first positive multiple of the period. Until first availability the device has no reading. Codes round to nearest with ties to even and clip to the representable range. The private log records clipping. No bit layout or validity flag is assigned on a wire.

| Instrument and order | Candidate range and resolution | Rate / delay / first ready | What to challenge |
|---|---|---|---|
| IMU rates then specific force, body forward/right/down | Signed 16 bits each, 1/64 °/s and 1/256 m/s², lower limits −512 °/s and −128 m/s² | 200 Hz / 5 ms / 10 ms | Split reads, overrun and missed ready edge |
| Pitot differential | Signed 16 bits, −8192 to 8191.75 Pa, 0.25 Pa | 50 Hz / 20 ms / 40 ms | Trapped total pressure, negative differential |
| Barometer | Unsigned 20 bits, 0 to 262143.75 Pa, 0.25 Pa | 50 Hz / 30 ms / 50 ms | Static port lag and a conversion spanning the next acquisition |
| Optional magnetic field, body forward/right/down | Signed 16 bits, −327.68 to 327.67 µT, 0.01 µT | 25 Hz / 10 ms / 50 ms | Axis orientation and motor interference |
| GNSS geodetic position, altitude ASL, N/E/D velocity | Signed 32 bits at 10⁻⁷ degree and 0.01 m, signed 16 bits at 0.01 m/s | 5 Hz / 120 ms / 320 ms | Startup without a fix, missing messages and altitude datum |
| Power group, including shaft speed | Unsigned 16 bits at 1 mV, signed 16 bits at 0.01 A, unsigned 16 bits at 1 rpm | 20 Hz / 10 ms / 60 ms | Brownout, stalled shaft and missing tachometer pulses |

The prototype combines power channels for inspection. In the proposed wiring, voltage and current share I²C with air data and the compass. Shaft pulses arrive separately. GNSS transmits toward the PL. A future real receiver needs a specific message, datum and baud rate. The idealized delay here excludes serial transfer. At 115200 baud with 8N1, 80 bytes alone would take 6.94 ms. A 13-byte IMU burst at 1 MHz would take 104 µs before any gaps. These are wire-time estimates.

### Mechanical outputs to review

| Candidate output | Bench travel | Review question |
|---|---|---|
| Elevator | ±20°, 60°/s maximum | Does a missing pulse hold, relax or move to a configured position? |
| Left and right ailerons | Opposing ±18°, 54°/s maximum | Use two outputs to expose a single jam? The current aerodynamic model has one roll input. |
| Rudder | ±25°, 62.5°/s maximum | How much delay, deadband and backlash should the linkage introduce? |
| Electric speed controller | 0–100% request, 900 W maximum in the model | What qualifies as armed, and what happens after signal loss or restart? |

A candidate bench stimulus is a 20 ms frame with 1–2 ms pulses and 1.5 ms surface centre. The motor needs its own range and arming review. This original study used manual travel limits and the power-cut ramp. The [five-output replay](harness.md) adds recorded pulses in a separate experiment. Real electrical compatibility, power rails, grounding, connectors, pin assignments and safe states need separate review.

### What the current lab supports

The [pinned platform](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/blob/141b98a1194f454abf54e057d19d16ea11561d5f/src/arm/platform.cpp) has optional SPI and I²C paths. Its SPI engine binds reset, chip select, serial clock, MOSI and MISO. The I²C engine resolves open-drain clock and data. The SPI fixture has no dedicated data-ready input in that binding. A separate path is needed for an interrupt. The existing model can keep select asserted between byte requests. The 100 ns gaps are specific to this prefix of the stock transaction. Other workloads may change them.

On the rootless cloud build, 20 stock adapter checks and both stock single-guest integrations passed. They exercised the existing lab devices. The original split-reading study never opened a board connection. There is no verified flight-device mapping through the [lockstep host](lockstep.md) yet.

## Next review and test

1. Use the approved dedicated SPI IMU with a separate ready signal and a coherent six-axis burst. The [test device](imu.md) uses a ready level and an overlap bit. Choose a real part before assuming those semantics for hardware.
2. Review startup, timing and loss behaviour for the chosen sensors and actuator channels. Actual device observations and agreed status bits are the only inputs to the aircraft. Keep raw source rows, sample indices, truth, clipping provenance, simulated fault switches and observer timestamps private.
3. With agreed signals and Abdullah's implementation, record a transfer across a 5 ms hold. Compare selection, clock edges, actual bytes and the observed AXI completion. Test before, at and after publication. If the board stops, retain the last settled boundary and unfinished transaction, report the halt and never synthesize an answer. Distinguish late simulated responses from a host timeout.
4. Review Level 1 numerical targets separately before implementing its verdict.

## Reproduce

After [portable setup](CLOUD.md) run from the project root.

```bash
mkdir -p runs
out=$(mktemp -d runs/tern-rack.XXXXXXXX)
python3 tools/avionics.py --build build/cloud --output "$out/report"
ctest --test-dir build/cloud -R '^dynamics\.avionics$' --no-tests=error --output-on-failure
```

Open `$out/report/avionics.html`. The two fresh roll processes must match. The local CSVs contain private sources and conversion events. Events due after the last world tick are marked outside the recording. The [tests](../tests/avionics.py) sweep 2,401 synthetic and 127 capture-based start times in 10 ns increments and check missed conversions, startup, clipping, timestamps and data isolation. They reject missing or malformed clock edges.

For the optional stock integrations, activate the prepared lab build environment and use the fresh `out` above.

```bash
export PYTHONDONTWRITEBYTECODE=1
export VZLAB_SPI_TEST_OUTPUT="$PWD/$out/spi" VZLAB_I2C_TEST_OUTPUT="$PWD/$out/i2c"
ctest --test-dir build/zedboard -R '^(spi|i2c)\.(adapter-.*|single)$' --no-tests=error --output-on-failure
```

The saved prefix is the first 53 lines beginning with `SPI ps=` in the passing `spi.single` bus log. It includes idle, select and 17 records per byte. To inspect the corresponding prefix on a fresh run, use `grep '^SPI ps=' "$out"/spi/single/sessions/*/bus.log | head -53`. Preserve the original and compare intervals independently of boot time.

The recording is a 10 s untrimmed flight in still air. The synthetic field is a constant (18, 2, 46) µT north/east/down vector rotated into the body. Voltage is nominal, current follows the simple pack law, and the IMU has no mounting offset. Noise, drift, filtering, startup calibration, bus contention and electrical transients are omitted to isolate conversion timing. See [Iron Bird](iron.md) for separate fault experiments on the Cub.
