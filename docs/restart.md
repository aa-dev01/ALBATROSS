# The current at the end of the ramp

**At 110 ms the recorded battery monitor publishes 1.43 A.** Feeding it the mean power used by a more accurate energy integral would give 1.29 A. Both calculations start with the same five wires, the same power cut and the same explicit restart.

[All 60 integrations](evidence/restart-resolution.csv) · [Receiver and dynamics experiment](../tests/restart_resolution.cpp) · [Recorder cross-check](../tests/restart_resolution.py)

## Shift the pulse train

Start airborne with the motor at 30%. Send 50 Hz pulses with all four surfaces centred. Omit the right aileron in frames two and three. The first frame ends at 20 ms or 24.999 ms. The [45 ms timeout](interlock-audit.md) therefore falls at 65 ms or 69.999 ms. The fourth frame restores valid widths. A separate enable at 85 ms starts the ESC ramp from zero. At that instant even the later set of pulses has completed, by just 1 µs.

The receiver gets every rising and falling edge. The current bench samples the controls just before closing each 5 ms interval, with events at the boundary still pending. Both trials therefore credit 270 W through 65 ms and zero for the next step. The later cut actually carries **1.34973 J** more shaft energy.

| Cut with enable at 85 ms | Integrated command through 120 ms | Bench shaft energy | Error |
|---|---:|---:|---:|
| 65.000 ms | 18.2390625 J | 18.3375000 J | +0.0984375 J |
| 69.999 ms | 19.5887925 J | 18.3375000 J | −1.2512925 J |

The early cut already lies on the grid. Its remaining error comes from applying the end of the rising ramp to the whole step. The ESC advances at 1.25 per second on a 900 W motor. For this short experiment the requested shaft energy in joules is 270 times seconds before cutoff plus 562.5 times the square of seconds since enable. The ramp never reaches its target.

## Does better energy mean better motion?

Each integration uses one fixed JSBSim step from initialization. The alternate input is the exact shaft energy over a step divided by its duration. The [results](evidence/restart-resolution.csv) include two cut phases crossed with two enable phases, plus a midpoint trial. At each phase the test compares six periods down to 1 µs. Here is the late cut with an 85 ms restart. The two impulse columns sum the simulated thrust and body-x propulsion moment respectively, each multiplied by the step duration.

| Method | Thrust impulse (N·s) | Roll impulse (N·m·s) | Final rpm |
|---|---:|---:|---:|
| 5 ms endpoint | 1.033826 | −0.033576 | 5089.653 |
| 5 ms mean | 1.041474 | −0.035849 | 5104.737 |
| 10 µs mean | 1.038751 | −0.035841 | 5105.367 |
| 1 µs mean | 1.038746 | −0.035841 | 5105.368 |

At the late cut, mean power reduces the absolute rotor error from 15.72 to 0.63 rpm. At the early cut it **increases** the error from 0.61 to 0.72 rpm. Even exact input energy leaves errors in the coupled integration. The fine step estimates numerical sensitivity inside the same model. It cannot resolve the [disagreement with independent propeller data](flight-audit.md).

## What the observer receives

The [recorder check](../tests/restart_resolution.py) independently builds edge tapes for the existing 200 Hz bench. It compares shaft energy, remaining nominal energy in Wh, thrust impulse and final rpm. The observer acquires at 100 ms and publishes at 110 ms. One nanosecond before publication the previous conversion still reports 14.85 A. The negative control replaces only the shaft field in the acquisition row, leaving the publication schedule intact.

| Enable | Recorded current | Substituting mean power |
|---|---:|---:|
| 85.000 ms | 1.43 A | 1.29 A |
| 87.500 ms | 1.29 A | 1.14 A |
| 89.999 ms | 1.14 A | 0.99 A |

During a linear ramp the 5 ms mean lags the endpoint by half a step. At 1,125 W/s that is 2.8125 W, or 0.149 A at the nominal 85% efficiency and 22.2 V. Quantization accounts for the 14 or 15 counts. This check reaches the [conversion used by the battery monitor](shared.md). It exercises no bus transfer.

**Keep the published dynamics unchanged.** Any future integrator needs separate interval energy and instantaneous acquisition values. These trials hold surfaces centred, use the existing nominal electrical calculation and omit pack sag. They establish neither peak mechanical loads nor physical shutdown times.

## Reproduce

After [portable setup](CLOUD.md), run the numerical experiment and bench comparison, or check the saved measurements against the existing recorder.

```sh
ctest --test-dir build/cloud -R '^tern[.](outputs|output-flight|trip-resolution|restart-resolution)$' --no-tests=error --output-on-failure
python3 tests/restart_resolution.py docs/evidence/restart-resolution.csv build/cloud/dynamics/tern-bench
build/cloud/dynamics/tern-restart-resolution
```
