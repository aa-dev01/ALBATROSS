# From a recorded IMU read to a live board

**Keep the stepped SystemC run as the reference.** The [combined rig](rig.md) replays known inputs and parks clocks between fixed reads. [Lockstep](lockstep.md) pauses a real guest mid-transaction, but the world there still flies from a tape. Neither can yet feed a live aircraft output back into Tern. The first useful milestone is a read initiated by Abdullah’s reader, with every observed bit traceable to one past conversion.

## Active RTL experiment

Can link-time optimization (LTO) reduce the cost of crossing the model ABI millions of times? The [optional build](../board/CMakeLists.txt) relinks the pinned Verilator C++ model, wrapper and runtime with GCC 14 Release and LTO in a separate module. The [direct driver](../board/clock/direct.cpp), guest, logging and virtual clock schedule stay fixed. The experimental module has its own hash. Ordinary builds and the sibling lab keep their original binaries.

The [19-boot capture](evidence/rtl-study.json) includes 13 polling runs. One paired SystemC/QEMU reference sharing CPU 0 took 35.559 s. Four fresh direct/LTO pairs alternated order, followed by one loaded pair and two separate profiling runs. The cloud host exposed five logical CPUs on AMD EPYC 9V74, a four-CPU quota and Linux 6.18.64. Host busy fractions were 21.2–22.0% across the first four pairs and 62.3% with two busy workers.

Every polling boot covered **20 ms** at 100 MHz fabric, one modeled ns per ARM instruction, 1 µs synchronization interval and 5 ms world holds. It completed 666,656 GP0 transfers. The time ledger balances exactly at 8,666,845 instructions plus 11,333,155 ns of bus waits.

| Polling path | Wall seconds (range) | M ARM instructions/s | Sim / wall | Release gap p99 |
|---|---:|---:|---:|---:|
| Direct, four runs | 3.099 (2.418–3.472) | 2.828 | 0.006526× | 825.618 ms |
| Direct + LTO, four runs | 3.183 (2.452–4.202) | 2.755 | 0.006358× | 933.471 ms |
| Direct, loaded once | 4.488 | 1.931 | 0.004456× | 1,308.819 ms |
| Direct + LTO, loaded once | 3.415 | 2.538 | 0.005857× | 1,141.492 ms |

Each four-run cell is the median of that metric. Elapsed time includes launch and save through exit. With four releases, nearest-rank p99 is just the longest of three gaps per boot. LTO won one of four ordinary pairs and its median wall time was 2.7% higher. The single loaded reversal warrants no speed claim. **Leave LTO opt-in.** These numbers characterize a polling diagnostic only.

### What stayed observable

- The [audit](../tools/rtl_study.py) compares every bus segment, IRQ and UART byte with SystemC, checks the clock ledger, window messages, handshake counts and world bytes, and reconstructs transfers that straddle a hold. Both profiled paths made 5,999,960 model evaluations and agreed at all 25 sampled rising edges around the holds. [Read 333,323](polling.md) remains in flight at 10 ms. These are sampled observations, with no comparison of every internal net.
- Six further boots exercise compute, polling and WFI interrupts on SystemC, direct and direct + LTO. Each matches **within its own schedule**. At 1 ns sync and 1 ns holds across 25 µs the first IRQ enters at 4,960 ns with PC 0x1002fc. At 1 µs sync and 5 ms holds across 20 ms it enters at 4,970 ns with PC 0x1002f8. Widening the quantum or merging callbacks risks changing guest-visible behavior even with identical UART output.

The [offline regression](../tests/polling.py) compares all 60 polling observation hashes to the [earlier study](evidence/polling.json), and both interrupt traces and the 1 ns device tree to the [cloud lockstep capture](evidence/lockstep-cloud.json). Run `python3 tests/polling.py` without the board.

### Next performance experiment

**Completed in [Round 10](dispatch.md).** The original plan below explains why the profile separates QEMU work from model evaluation.

In the direct profile, model evaluation cost 0.821 s of 2.936 s, logging 0.471 s and the remaining dispatch and between-callback interval 1.232 s. The LTO values were 0.891, 0.651 and 1.408 s of 3.404 s. Timers include measurement overhead and preemption. Even removing the whole direct model bin with everything else fixed would yield only about 1.39×. The residual includes unsampled work and cannot be attributed entirely to QEMU.

1. In a separate profile build, count and time translated execution exits, GP0 entry to `engine->access`, completion to `rp_restart_sync_timer` and timer callbacks in the [private emulator](../board/clock/direct.patch). Charge nested intervals once and report unassigned time. Pair wall with thread CPU time to expose descheduling.
2. If packet setup is material, move direct dispatch ahead of unused Remote-Port packet encoding, retaining validation, virtual wait accounting, IRQ delivery and timer restart. For trace cost, separately test buffered writes with identical bytes and explicit flush at holds. Change one variable per pair.
3. Alternate uninstrumented pairs on fixed affinities, with and without load. Validate against stepped and continuous references for each schedule. Reject the first differing event. Keep both active clock edges, all waits and READY sampling. The reset-only fast path has no justification on arbitrary aircraft logic.

## Minimal live runner plan

This is a proposed host integration sequence. The [approved boundary](first-breath.md) leaves aircraft logic, registers and firmware with Abdullah. Keep the current rig and diagnostic runs reproducible alongside each addition.

1. **Reader only.** Obtain the compiled reader top, clock/reset conventions, pin directions and the observable indication of a completed read. Give it sole ownership of CS_n, SCLK and MOSI. Remove the fixed AXI initiator and stock SPI master from this path. Retain the IMU plugin, resolved MISO, separate DRDY and passive observer. Keep the fabric running from reset. Start with fixed pilot controls, one world step at a time. QEMU can wait until an ARM interface exists.
2. **One causal grant.** At time t admit only conversions ready at t from already committed steps. Settle the sensor and DRDY before a coincident selection. Advance the board over [t, t + 5 ms), observing both clock edges, bus handshakes and timestamped actuator edges. Stop before consuming external events at the endpoint. Preserve any open burst, pending wait, timer and partial pulse. Test [pin and timer ties](rig.md#an-exact-5-ms-tie) explicitly. The diagnostic lockstep worker settles same-time updates before its hold, so the live adapter needs a distinct pre-admission barrier for external events.
3. **Commit once.** Extend the [coordinator](../tools/lockstep.py) and [world worker](../world/main.cpp) with a versioned exchange. A numbered WINDOW carries the interval end and observed output transitions. STEP advances Tern once using those transitions in timestamp order. DONE returns only newly due device data and scheduled levels to the device host. Validate sequence, clock, lengths and ordering before RESUME. Acquire the IMU at 5 ms and publish at 10 ms. Keep startup invalid. Events exactly at the end belong to the next grant. Never send private world rows to the guest.
4. **Add feedback in stages.** When supplied, attach the ARM guest and preserve a blocked GP0 request across holds. Bind the slower inputs individually. The current shaft interpolation uses a future sample. Propose phase accumulation using the last committed rpm throughout each grant, carrying phase and any unfinished 500 µs pulse across holds. The [offline comparison](shaft-phase.md) found an extra pulse on the prescribed stop and 57 rises crossing a world boundary on the powered roll. A [one-step delay](shaft-phase.md#what-if-every-pulse-arrives-one-step-later) preserves periods but moves one pulse beyond the powered recording. Agree on the timing convention before binding this input. For the five outputs, switch from recorded stimuli to observed pulse edges, carry the receiver and interlock state, and retain the [approved loss and re-enable policy](first-breath.md). Reject unrepresentable pulse times until a resolution rule is agreed. A reader alone demonstrates acquisition. Feedback requires an observed output changing motion and a subsequent conversion.
5. **Record and fail closed.** Keep a private run identity, model versions, seed, admitted inputs, conversions, resolved edges, observed read completions and motion. Match the [deck observer](tern-deck.md) to that history. A missing completion stays missing. Abort on stale grants, disconnect, malformed data or watchdog expiry. Require a settled final boundary and matched step totals before saving a complete run. Preserve failed prefixes separately. Current holds survive only while the processes live.

First tests should cover reset, invalid startup, a normal read, [same-edge deselect and retry](imu.md#the-final-falling-edge-must-be-visible-while-selected), publication mid-burst, a missed conversion and recovery. Compare serial bits with actual reader results where exposed. Then split a transaction across a hold and inject a stale release. Repeat under host load with identical simulation traces. Level 1 remains open.

## Reproduce the timing study

Use the [prepared board build](CLOUD.md) with testing, GCC, generated lab C++ and [both private emulators](direct.md#reproduce). Allow about 1 GB of free capture space. The second command on the capture reads back the raw logs. Git carries only the compact summary.

```bash
source .deps/zed-host/activate
export ALBATROSS_CLOCK_BUILD="$PWD/build/cloud-board" ALBATROSS_CLOCK_TIMEOUT=180
cmake --build "$ALBATROSS_CLOCK_BUILD" -j2
cmake --build "$ALBATROSS_CLOCK_BUILD" --target clock-rtl-lto clock-direct-profile -j2
mkdir -p runs
out=$(mktemp -d "$PWD/runs/rtl.XXXXXXXX")
python3 tools/rtl_study.py --output "$out/compare"
python3 tools/rtl_study.py --verify "$out/compare"
```
