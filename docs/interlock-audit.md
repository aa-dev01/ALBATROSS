# The last microsecond

Open [the viewer](evidence/last-microsecond.html) locally at **69.999 ms**. Press **+1 µs**. Ideal shaft energy rises by 0.00027 J. The flight bench credits another **1.35 J**. To understand why, separate two clocks.

## When does power turn off?

The simulated [five-channel receiver](../dynamics/include/albatross/tern_outputs.hpp) times pulses in integer microseconds. The approved timeout is 45 ms. A grant can finish just before processing events at its end. At that instant it must still be possible to inspect the preceding state. The first event in the next grant must honor any timeout due there.

Before this fix a direct caller could advance to 45,000 µs with that endpoint excluded and immediately submit a falling edge. A valid width could refresh the oldest channel before the receiver checked its deadline. In the reproducer, four channels received 1,500 µs widths at 20 ms. The right aileron rose at 43.5 ms and fell at 45 ms. At 50 ms the old receiver was armed at 33.75% motor. Processing the same instant inclusively left it off. The existing bench and deck already settled their boundary first.

All event entry points now process any pending expiration themselves. A pulse straddling a trip loses its rising edge. The deck supplies completed widths directly, so a width admitted after expiry counts toward a **new** set. Power still needs all five fresh widths and explicit enable. [The test](../tests/outputs.cpp) covers 5 channels × 2 ways to finish a grant × 3 falling times × 1,003 widths from 999 through 2,001 µs. It also checks a coincident rising edge, direct width and enable.

In [15 ten-second edge replays](../tests/output_flight.py) a single 44,999 µs gap leaves the airborne model at 270 W. A 45,000 or 45,001 µs gap trips it. The early enable at 50 ms fails. Restored pulses at 60 ms leave the motor off. A second enable at 80 ms produces 5.625 W at 85 ms. This exercises the simulation policy. A real ESC, physical disconnection, power rails and reset behavior remain untested.

## How much power reaches the equations?

[Shift the falling edges](../tools/interlock_audit.py) together while keeping every pulse width fixed. Omit the second and third right aileron pulses and withhold enable. Power drops 45 ms after the first right pulse. All six trip times from 65.000 to 69.999 ms yield the **same 2,000-row CSV**. Only the seventh changes it.

| Expiry in ms | Ideal shaft energy in J | 200 Hz energy in J | Omitted J |
|---:|---:|---:|---:|
| 65.000 | 17.55000 | 17.55000 | 0 |
| 65.001 | 17.55027 | 17.55000 | 0.00027 |
| 66.250 | 17.88750 | 17.55000 | 0.33750 |
| 67.500 | 18.22500 | 17.55000 | 0.67500 |
| 68.750 | 18.56250 | 17.55000 | 1.01250 |
| 69.999 | 18.89973 | 17.55000 | 1.34973 |
| 70.000 | 18.90000 | 18.90000 | 0 |

The [bench](../dynamics/tern/bench.cpp) advances the receiver through a half-open interval and feeds the last command to JSBSim for the full step. At 69.999 ms this removes the entire final interval. At exactly 70 ms the trip belongs to the next one. This discontinuity is a sampling artifact. Preserve the edge trace alongside the flight CSV.

## A finer control

[Repeat the isolated power step](../tests/trip_resolution.cpp) at six fixed integration periods. Hold each period constant from initialization. At 70 ms compare rotor speed with the 1 µs run of the same model. The alternative column spreads the exact shaft energy over each step by averaging the power. It is an offline numerical experiment only.

| Timeout | 5 ms end sample | 5 ms mean power | 1 µs reference |
|---|---:|---:|---:|
| 65.000 ms | 5,225.121 rpm | 5,225.121 rpm | 5,225.007 rpm |
| 69.999 ms | 5,225.121 rpm | 5,243.629 rpm | 5,243.400 rpm |

In the second case the absolute error falls from 18.279 to 0.229 rpm. See [all twelve comparisons](evidence/trip-resolution.csv). Mean power preserves the integral here. It cannot reproduce the timing of peak loads, guarantee correct motion during surface travel or resolve the [independent propulsion discrepancy](flight-audit.md). The published 200 Hz dynamics remain unchanged. Before adopting a different integration scheme, compare irregular cuts and restarts, actual ESC response, pack draw, surface travel and convergence of the forces and moments. Keep the approved timeout independent of any integration method.

The [restart study](restart.md) continues through explicit re-enable. Mean power improves some motion estimates while biasing a 100 ms current sample by nearly 0.15 A.

## What a real trace needs to show

For a ground review with propulsion inhibited, keep the raw capture of all five channels, reset, the independent enable path and the actual output of the inhibit mechanism on one calibrated timebase. Record hardware and software revisions, sample resolution, clock drift and uncertainty. Compare the last valid falling edge, timeout, first complete set of new widths, explicit enable and first evidence of resumed drive separately. If uncertainty spans the deadline, report the ordering as unresolved. A 200 Hz record cannot distinguish any of the first six cases above.

Even a confirmed inhibit signal cannot establish when mechanical torque disappears. That needs [independent installation evidence](flight-audit.md#ground-evidence-still-needed) from a qualified facility. A stopped shaft sensor alone is ambiguous.

## Reproduce

After [portable setup](CLOUD.md), run from the project root.

```sh
ctest --test-dir build/cloud -R '^tern[.](outputs|output-flight|trip-resolution)$' --no-tests=error --output-on-failure
python3 tools/interlock_audit.py
python3 tools/interlock_audit.py --phase-us 4999 5000
build/cloud/dynamics/tern-trip-resolution
```

The Python output includes each group’s full CSV digest. The viewer distinguishes those seven replays from calculated intermediate positions. The 1 µs experiment refines the simulator’s own time step. Physical accuracy remains open.
