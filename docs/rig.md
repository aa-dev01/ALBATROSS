# Two failures, one flight

Open [the standalone replay](evidence/rig.html) at tick 206. Remove the I²C hold. Compass read 11 comes back, but the sign of the roll rate stays negative. Restore the right aileron pulse. Both ailerons now travel 1.620° and the rate turns positive. The switches select four independently recorded ten-second runs.

| What changed | First difference from the healthy run |
| --- | --- |
| Right pulse absent | No rising edge at 0.998440 s on channel 4 |
| Mechanical response | Tick 201 at 1.005 s. Right travel stays zero instead of moving 0.270° |
| IMU on SPI | First differing serial sample at 1.015002100 s, read 203 |
| Visible sign change | Acquisition 206 at 1.030 s. Read 207 carries FF D6 (−0.65625°/s) instead of 00 04 (+0.06250°/s). The low byte crosses AXI at 1.035002290 s |
| Slow instrument model | The first changed compass conversion publishes at 1.050 s. This timestamp belongs to the observer |
| I²C hold alone | First changed line event at 1.999906500 s. Reads 7–13 time out. SCL releases at 2.010605130 s. All four final requests complete |

The I²C experiment leaves the entire SPI, discrete pin and aircraft histories identical for either aileron setting. A stuck pressure sensor can hide another instrument without changing the open-loop flight. A future controller may react differently.

## What runs together

1. [The runner](../tools/rig.py) records fixed 50 Hz airborne commands, seed and effects. The [Tern dynamics bench](../dynamics/tern/bench.cpp) advances JSBSim every 5 ms, respecting actuator pulse timing within each interval. Each sensor contributes a conversion only when due. The observer keeps the source rows and provenance private.
2. [One SystemC kernel](../board/rig.cpp) hosts the stock SPI and I²C engines, fixed AXI test initiators, five world-side device plugins, DRDY, serial and shaft signals and five independent actuator wires. The runner admits only quantized device codes and scheduled levels. The bus fault setting is a host fixture control. No observer timestamps or labels enter a sensor word.
3. At startup both resets are asserted, DRDY is low, GNSS idles high and the six other discrete lines are low. Both controllers leave reset at 40 ns. The first four I²C reads move to the real start of the tape and return invalid data. IMU read 1 at 5 ms is invalid. Acquisition 1 appears at 10 ms. No fabricated prior conversions are loaded.
4. The fixed [SPI schedule](imu-stream.md) runs every tick. All four slow devices keep publishing for the full ten seconds. Thirteen further [I²C reads](shared.md) surround 2.000 and 2.010 s. The second update falls inside a compass read and the kernel retains the unfinished transaction across the 5 ms boundary. The last IMU read drains for 10 µs without another world step. The two 100 MHz test clocks park separately between fixed operations after idle checks. The I²C clock stays active throughout the long hold. This shortcut is specific to the fixture.
5. The auditor checks serial bits against SPI AXI responses and all 17 I²C transactions against resolved line changes, acknowledgements, register counts, AXI bytes and conversions. It checks every [GNSS](gnss.md) and [shaft](shaft.md) transition. The five remaining pins supply observed rising and falling edges. The runner checks the edge pairs, rejects off-grid times and incomplete pulses, then feeds the measured transitions into the world-side pulse receiver for a second flight. All 2,000 private rows must match byte for byte.

This is two-pass open-loop replay. It uses precomputed input histories, including shaft crossings interpolated between successive shaft speeds. It cannot provide causal feedback to a live guest. A guest connection will need an agreed shaft scheduling rule and a live owner for each signal. There is no guest, interrupt handler, UART receiver, shaft counter or aircraft pulse generator in this setup. The rig cannot qualify Level 1.

## An exact 5 ms tie

Run `ctest --test-dir build/cloud-board -R '^board\.rig-boundary$' -V`. This [synthetic control](../tests/rig_boundary.py) uses the combined stock engines. It shortens only the test SCL hold to 94,870 ns from 1.999905130 s. The transaction times out at 1.999946220 s. The device timer now expires at **2.000000000 s**, exactly 400 grants from boot. Synthetic pin edges bracket it by 1 ns, with three more on the boundary and one later. They test event routing only.

| Observer point | What the test requires |
|---|---|
| End of [1.995, 2.000) s | One edge seen, timer still due at 2,000,000,000,000 ps. |
| Resume at 2.000 s | Frame 400 publishes. DRDY rises. At the timer drain the three coincident edges have also arrived, bringing the count to four. Both I²C lines return high exactly once at this timestamp. |
| End of [2.000, 2.005) s | Six edges total, in order, and the next SPI record owns the boundary publication. |

Keep `last < end <= next` in [the runner](../board/rig.cpp). On this kernel `SC_RUN_TO_TIME` reaches the endpoint before executing the events due there. The timer pause occurs **on resume**, when the new grant has a later end. The runner settles current deltas and drains the device at the original timestamp. Allowing `last <= end` would hide early consumption. The check makes no claim about callback order across unrelated same-time signals. A different scheduler must pass this test before using the same rule.

See the [live runner plan](host-bridge.md) for what must change before a reader can drive the bus.

## Reproduce and branch

With [cloud setup](CLOUD.md) and the configured rootless lab, run from the project root.

```sh
cmake --build build/cloud-board --target tern-rig tern-bench -j2
out=$(mktemp -d runs/rig.XXXXXXXX)
python3 tools/rig.py --output "$out/clean"
python3 tools/rig.py --replay "$out/clean" --right lost --output "$out/lost"
python3 tools/rig.py --replay "$out/clean" --bus held --output "$out/held"
python3 tools/rig.py --replay "$out/lost" --bus held --output "$out/both"
python3 tools/rig.py --replay "$out/both"
ctest --test-dir build/cloud-board -R '^board\.rig$' --no-tests=error --output-on-failure
ctest --test-dir build/cloud -R '^rig\.replay$' --no-tests=error --output-on-failure
```

A replay regenerates the source, checks stored inputs and observations, reruns the mechanics and verifies the manifest. A branch inherits all settings except explicit changes. It starts fresh, checks the parent first and saves the first different tick and event times in `differences.json`. A null field means equal histories for that stream. Use a fresh destination every time. The [curated evidence](evidence/rig) retains nine SPI windows, a pulse excerpt, I²C events and full trace hashes per trial. Portable tests regenerate the flight, signal inputs and device conversions and check the archived excerpts. Only the lab test regenerates the complete measured logs.

| Independent switch | Fixture assumption |
| --- | --- |
| `--right early\|tie\|late\|lost` | Shift both edges of frame 50 by −1, 0, +1 µs or omit the right pulse |
| `--right timeout`, `--right reenable` | Omit right frames 50 and 51. The second case adds a separate enable at 1.080 s |
| `--bus clean\|silent\|stretch\|held` | Existing healthy, NACK, short stretch or long pitot hold |
| `--blockage` | Trap the total pressure from 1.000 s until 2.400 s. Static pressure changes normally |
| `--noise`, `--drift`, `--seed N`, `--miss` | [IMU effects](imu-stream.md) and optional loss of acquisition 206 |
| `--gnss-fault clean\|missing\|short`, `--omit-shaft` | Change message 5 or omit the first pulse at or after 1.240 s |
| `--lag`, `--jam` | Half right servo travel rate or freeze actual right travel from 1.000 to 1.120 s while targets continue |
| `--outage` | Interrupt motor input from 1.000 to 1.240 s. Keep ESC motion and avionics supply. No pack sag or brownout model |

Use `--no-jam` and the corresponding negative flags to remove effects. All new effects are synthetic. The fixed airborne tape starts with motor enabled at 30%. That assumption grants no permission to arm hardware.

## Motor interlock

[The boundary audit](interlock-audit.md) tests exact ties, restart and the energy lost when a trip falls between dynamics steps. Keep the pulse recording with the CSV.

```sh
out=$(mktemp -d runs/interlock.XXXXXXXX)
python3 tools/rig.py --output "$out/trip" --right timeout
python3 tools/rig.py --replay "$out/trip" --right reenable --output "$out/restart"
python3 tools/rig.py --replay "$out/restart"
```

The last complete right pulse falls at 0.980 s. The [receiver](first-breath.md#five-output-channels) holds its target through a single omission. Two omissions take the gap to 45 ms at 1.025 s. Tick 205 has just completed with 270 W. The expiry belongs to the interval beginning there. Tick 206 ends at 1.030 s with zero shaft input and the left aileron returning toward centre. After pulses return at 1.040 s the surfaces respond again. Power stays off.

Both runs have identical PWM edges. The second adds one host enable at 1.080 s. The first changed row is tick 217 at 1.085 s with 5.625 W. The first different discrete event occurs at 1.090822160 s, SPI at 1.095004740 s and I²C at 1.110 s. [The lab test](../tests/rig_replay.py) checks these six trials, including the four archived combinations above.

The bench accepts ordered `time_us channel level` rows on standard input. `tern-bench edges --sources` starts airborne. `tern-bench reset --sources` starts with the motor disabled. Channels 0–4 are elevator, left, right, rudder and motor. Channel 5 is a host event with 0 for reset and 1 for enable. It never appears on the measured wires. At the same timestamp process the timeout first, then events in channel order. The [original isolated harness](harness.md) remains an independent control for short gaps.
