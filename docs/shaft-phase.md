# The turn that only one clock sees

**The simulated shaft stops after 124.8 turns. Holding the preceding RPM through each 5 ms step credits 125.0167 turns.** With the same zero starting phase, one calculation sends a final pulse and the other stays silent.

[Measurements](evidence/shaft-phase.json) · [Offline calculation](../tools/shaft_phase.py) · [Regression tests](../tests/shaft_replay.py)

Open the existing [shaft viewer](evidence/shaft.html) and compare **Bench stop** with **Bench loss**. The two ten-second pin histories match. After 1.600 s one rotor decelerates to rest while the other coasts at 520 rpm with its wire disconnected. Neither sends another rising edge.

That demonstration uses a completed recording. The [fixture](../tools/harness.py) knows the speeds at both ends of a step. An observer restricted to the last committed speed cannot see the ending sample yet. Recompute the same history offline, holding each starting value through its interval. The stop now produces an extra rise at **1.629871795 s**. Its 500 µs pulse ends at 1.630371795 s. The loss case stays silent. The changed observation comes entirely from the approximation.

## Where the extra fraction comes from

At 200 Hz, one turn takes 12,000 RPM-samples. The replay credits the average speed at the interval endpoints. Holding the initial speed instead changes that interval's contribution by half the drop in RPM. Across the whole recording all intermediate terms cancel.

```text
held turns − replay turns = (initial RPM − final RPM) / 24,000
                          = (5,200 − 0) / 24,000
                          = 0.2166667 turns
```

This identity concerns accumulated phase. Whether the extra fraction crosses a whole turn depends on the starting phase. Both calculations assume constant speed within each interval when locating a crossing. Neither calculation measures the true rotor position.

## Can a small shift cross a world boundary?

In the powered roll, turn 560 moves from 5.764959286 to 5.765354220 s. The 394.934 µs shift moves the rise across the 5.765 s boundary. In the first history the pulse is already high at that boundary. In the second it is still low.

| Recording | Rises, replay / held | Largest shift in matched rises | Rises in a different 5 ms step | Falls in a different step |
|---|---:|---:|---:|---:|
| Constant 5,200 rpm, 10 s | 866 / 866 | 0 | 0 | 0 |
| Powered roll, 10 s | 987 / 987 | 394.934 µs later | 57 | 66 |
| Cut through 1.855 s | 159 / 159 | 441.718 µs earlier | 2 | 4 |
| Cut through 10 s | 561 / 561 | 3.783752 ms earlier | 147 | 154 |
| Prescribed stop, 10 s | 124 / 125 | 8.480625 ms earlier | 3 | 5 |

Match rises by turn number from the common phase origin. Count the unmatched final turn separately. The fall comparison includes only matched pulses with both falls inside the recording. A transition exactly at a boundary belongs to the next interval. The shorter cut ends at the last sample before the [propeller table limit](tern.md#why-the-last-2066-rpm-need-a-warning). Later cut timings show sensitivity of the extrapolated model only.

**Keep the replay convention and identify any future timing rule separately.** A turn count alone misses the 57 changed rise intervals on the powered recording. A median alone misses the final extra turn in the stop. These observations leave the live timing choice open. No aircraft input or implementation changed.

## Reproduce

After [portable setup](CLOUD.md), run

```sh
python3 tools/shaft_phase.py build/cloud
python3 tests/shaft_replay.py build/cloud
```

The check integrates decimal RPM samples, searches the cumulative totals for each whole turn and compares every reconstructed reference rise to the existing fixture. It also checks a constant speed and changes the last sample to demonstrate which calculation depends on it. The optional SystemC replay continues to use the original pin histories.
