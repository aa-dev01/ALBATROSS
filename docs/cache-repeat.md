# How often does the same binary win?

**The cached clock flag stays opt-in.** In [Round 10](dispatch.md) it won six of six unloaded pairs. On a second pass it won five of six. With competing work the apparent gain was smaller than the typical difference between two copies of the control.

![Paired changes in wall time. Cache wins five of six idle and three of four loaded pairs. Identical runs also differ by up to 17 percent.](evidence/cache-repeat.svg)

Look at idle block 5. Caching appeared to cost 3.6%. Next to it, giving the unchanged binary the same position in the pair appeared to save 17.1%. The two comparisons ran at different times. Subtracting one from the other would assume the host behaved identically throughout the block.

[Measurements and input hashes](evidence/cache-repeat.json) · [Experiment](../tools/cache_repeat.py) · [Offline tests](../tests/cache_repeat.py)

## Four boots per row

Each row contains two adjacent pairs. One compares the cached clock setting against the original direct path. The other gives both positions the original executable. Within a row the candidate occupies the same position in each pair. The candidate runs second in odd rows and first in even rows. Which pair runs first rotates separately. Each boot starts fresh. No profile build participates.

The five logical CPUs on this AMD EPYC 9V74 host shared a four-CPU quota. The emulator ran on CPU 0 with thread affinity checked at the first hold. Idle means no added workers. Loaded adds one busy worker on CPU 0 and another on CPU 1. Host activity ranged from 21.0–22.9% and 42.8–44.5% respectively.

Each signed result below is the median of 100 × (candidate / control − 1) within pairs. The last column takes the absolute value before the median. It describes variation in this sample. It cannot provide a confidence bound.

| Load | Metric | Cache | Lower | Identical | Absolute identical |
|---|---|---:|---:|---:|---:|
| Idle | Elapsed | −12.51% | 5/6 | +5.69% | 7.36% |
| Idle | QEMU process CPU | −12.24% | 5/6 | +6.93% | 7.93% |
| Idle | Release p99 | −12.87% | 4/6 | +1.61% | 5.83% |
| Loaded | Elapsed | −8.51% | 3/4 | −10.93% | 14.12% |
| Loaded | QEMU process CPU | −8.58% | 3/4 | −10.28% | 14.00% |
| Loaded | Release p99 | −7.62% | 3/4 | −17.14% | 18.85% |

The parent collects child user and system CPU time. The separate [thread CPU profile](dispatch.md#where-the-dispatch-time-went) remains the place to inspect dispatch. The table below gives medians by arm for the real pairs only. Each boot has four 5 ms holds, so its p99 is simply the longest of three gaps after startup.

| Load | Arm | Wall s | Million ARM instructions/s | Simulation / wall | Release p99 ms |
|---|---|---:|---:|---:|---:|
| Idle | Control | 2.298 | 3.772 | 0.00870× | 605.8 |
| Idle | Cache | 2.062 | 4.203 | 0.00970× | 556.1 |
| Loaded | Control | 4.564 | 1.919 | 0.00443× | 1311.9 |
| Loaded | Cache | 4.040 | 2.147 | 0.00495× | 1005.8 |

The polling fixture still takes 8,666,845 guest instructions at 1 ns each plus 11,333,155 ns in AXI waits for 20 ms of simulation, with 100 MHz RTL and 1 µs sync. All 40 polling boots and four fresh IRQ boots matched their stepped SystemC observations byte for byte. The 1 ns microscope and 1 µs sleep schedules each retain their own reference. The six SystemC controls were decoded again from Round 10. The experiment provides no active flight deadline estimate.

## Reproduce

From a checkout, run the summary and regenerate the chart in a fresh directory.

```sh
mkdir -p runs
out=$(mktemp -d "$PWD/runs/cache.XXXXXXXX")
python3 tests/cache_repeat.py
python3 tools/cache_repeat.py --report docs/evidence/cache-repeat.json --plot "$out/plot.svg"
cmp docs/evidence/cache-repeat.svg "$out/plot.svg"
```

With the [Round 10 builds and environment](dispatch.md#reproduce), choose an allowed CPU and run the live study. To reuse verified raw controls, append `--reference PATH_TO_DISPATCH_STUDY` to the capture command. Omit it for six fresh SystemC boots.

```sh
python3 tools/cache_repeat.py --output "$out/study" --cpu 0
python3 tools/cache_repeat.py --verify "$out/study"
```
