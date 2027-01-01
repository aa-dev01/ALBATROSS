# A closer look changes the interrupt

**A hold every 8 ns let the WFI interrupt arrive 3 ns later than a hold every 10 ns.** The denser grid missed the instant the wire rose. Both boots printed the same answer.

[Show all 25 cases](evidence/irq-holds.json) · [Capture and verify](../tools/irq_holds.py) · [Offline checks](../tests/irq_holds.py)

## Look at transfer 180

Keep the same 3,993 ns timer on both sides. Hold the board at regular intervals and immediately resume it. Each hold forces the two clocks to meet. The CPU can therefore see an IRQ before the next periodic synchronization.

| Event | 8 ns holds | 10 ns holds |
|---|---:|---:|
| Compute exception (ns) | 4960 | 4960 |
| Poll exception (ns) | 9990 | 9990 |
| Last GP0 completion before WFI (ns) | 11030 | 11030 |
| IRQ asserted (ns) | 15020 | 15020 |
| Next scheduled sync (ns) | 15023 | 15023 |
| First hold at or after assertion (ns) | 15024 | 15020 |
| WFI exception (ns) | 15023 | 15020 |
| GP0 request 180 (ns) | 15029 | 15026 |
| GP0 completion 180 (ns) | 15040 | 15040 |
| Counter value | 1465 | 1465 |

With 8 ns holds, the last hold before the edge is at 15,016 ns. The scheduled sync wins at 15,023 ns. With 10 ns holds the next hold lands exactly on the rising edge. The first 179 GP0 requests and completions agree. Request 180 differs even though its completion, the whole bus event log and every UART byte agree.

## Which measurements preserve the reference?

Each cell compares a stepped run with its **own uninterrupted control** at the same sync interval. An equal result requires all transfers, bus events, UART, IRQ observations and simulated clock totals to match. The auditor also checks that the original syncs remain and extra syncs occur only on the hold grid. A change in the guest is an observed difference, never a successful lockstep comparison.

| Sync (ns) | 8 ns holds | 10 ns holds | 25 ns holds | 5,000 ns holds |
|---:|---|---|---|---|
| 1000 | Changed | Changed | Equal | Equal |
| 3990 | Equal | Equal | Equal | Equal |
| 3991 | Changed | Changed | Equal | Equal |
| 3993 | Changed | Changed | Equal | Equal |
| 4001 | Changed | Changed | Equal | Equal |

All 25 SystemC/direct pairs agreed byte for byte within their own schedule, including window messages, handshake counts and clock rows. Each continuous control also matched the [previous sweep](irq-alignment.md). For the compute IRQ, the earlier of the next hold and the periodic sync predicts the entry time in all 25 cases. The polling IRQ can arrive during an AXI transfer, so a prediction using just those two clocks is insufficient in general.

Each 10 ns grid reproduces the 1 ns reference’s GP0 transfers, IRQ extract, bus events and UART. That helps explain why changing the observation schedule can conceal a fault. **Record both the sync interval and hold period.** Keep an uninterrupted control. The original [lockstep](lockstep.md) and [dispatch](dispatch.md) results compare their own schedules and remain unchanged. This 25 µs experiment uses board-only holds. Even its longest period is just 5 µs. It never advances a 5 ms aircraft frame.

## Reproduce

Use `python3 tools/irq_holds.py --report docs/evidence/irq-holds.json` offline. With the [private drivers](direct.md#repeat-on-the-prepared-cloud-host) built, run

```sh
source .deps/zed-host/activate
export ALBATROSS_CLOCK_BUILD="$PWD/build/cloud-board" ALBATROSS_CLOCK_TIMEOUT=180
mkdir -p runs
out=$(mktemp -d "$PWD/runs/holds.XXXXXXXX")
python3 tools/irq_holds.py --output "$out/study"
python3 tools/irq_holds.py --verify "$out/study"
python3 tools/clock_diff.py "$out/study/3993-8/systemc" "$out/study/3993-10/systemc"
```

The last command exits 1 for the recorded difference. Inspect the IRQ entries and GP0 transfers separately. All measurements concern simulation order. Host elapsed time plays no role.
