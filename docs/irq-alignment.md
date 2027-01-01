# The same 193 bus events can hide a different instruction

**Three boots produced every expected UART byte and every bus event while interrupting a different ARM instruction.** The shortest misleading sync interval was just 11 ns. The other two were 1,331 and 3,993 ns.

From a checkout, compare the [aligned boot](evidence/clock/aligned) with [3,993 ns](evidence/clock/same-uart).

```sh
d=docs/evidence/clock
cmp "$d/aligned/bus.log" "$d/same-uart/bus.log"
cmp "$d/aligned/uart.log" "$d/same-uart/uart.log"
python3 tools/clock_diff.py "$d/aligned" "$d/same-uart"
```

Both comparisons are silent. The inspector exits 1 because it also checks the IRQ and request clocks. The new capture keeps the IRQ and stop lines from QEMU, excluding startup and shutdown banners. All bus rows, clock rows, UART bytes, IRQ extracts and worker output are preserved.

## Why three nanoseconds disappear

The FPGA raises the interrupt at 4,960 ns in both runs. The previous GP0 transaction completed at 970 ns and restarted QEMU's periodic sync timer. No transfer intervenes. At 3,990 ns the next sync coincides with the edge. At 3,993 ns the CPU runs three more modeled instructions before it sees the interrupt.

| Sync interval (ns) | Entry (ns) | Interrupted PC | Read 23 starts (ns) | Completes (ns) | Compute / poll / WFI ticks |
|---:|---:|---|---:|---:|---|
| 1 | 4960 | `0x1002fc` | 4966 | 4980 | 459 / 962 / 1465 |
| 1000 | 4970 | `0x1002f8` | 4976 | 4990 | 460 / 963 / 1467 |
| 3990 | 4960 | `0x1002fc` | 4966 | 4980 | 459 / 962 / 1465 |
| 3991 | 4961 | `0x100300` | 4967 | 4980 | 459 / 961 / 1464 |
| 3993 | 4963 | `0x100308` | 4969 | 4980 | 459 / 962 / 1465 |
| 3994 | 4964 | `0x10030c` | 4970 | 4990 | 460 / 963 / 1467 |
| 4001 | 4971 | `0x1002fc` | 4977 | 4990 | 460 / 963 / 1467 |

Read 23 starts six modeled instructions after exception entry. At 100 MHz the requests at 4,966 and 4,969 ns reach the same completion edge. In the later case the wait shortens from 14 to 11 ns. A start at 4,970 ns moves completion to 4,990 ns. This relationship describes that particular read in this fixture.

There is also a trap in comparing only the interrupted address. At 4,001 ns the CPU has time for one more complete loop. The PC returns to the same address while the first tick advances to 460.

## Predict it before looking at the guest

For the first interrupt, let `q` be the positive interval in ns. The delay to the next sync is `(-3990) % q` using Python remainder. The stock compute loop spans 11 ARM instructions, from `0x1002f0` through the branch at `0x100318`. Each instruction costs 1 ns in this model. Starting at the reference interrupted instruction, advance by the delay modulo 11. The [auditor](../tools/irq_alignment.py) checks that prediction against the firmware hash, entry times and PC at all 81 settings. Inspect the loop on the prepared host with

```sh
arm-none-eabi-objdump -d --start-address=0x1002f0 --stop-address=0x10031c build/zedboard/arm_generated/firmware.elf
```

The [sweep](evidence/irq-alignment.json) covers all 32 divisors of 3,990, each divisor plus one, the original 1,000 ns interval and two full turns of the loop from 3,990 through 4,012 ns. Duplicate settings run once per driver. Each setting gets a fresh 25 µs SystemC boot and a separate direct boot of the same diagnostic. Both drivers agreed byte for byte at each setting, including the full sync sequence. The 10 and 3,990 ns cases also matched their historical captures.

Across settings only the 32 divisors reproduced the 1 ns reference when excluding the periodic sync sequence itself. Forty settings matched the first counter value. Thirty-five matched the full UART. Thirty-four matched the first PC. Full comparison includes every GP0 request and completion, IRQ packets and entries, bus events, UART and simulated time accounting. No RAM or register snapshot is implied. The first interrupt alone explains why the other 49 settings fail. A different guest or a different boundary schedule needs new evidence.

## Reproduce

Run `python3 tests/irq_alignment.py` or `python3 tools/irq_alignment.py --report docs/evidence/irq-alignment.json` offline. With both [private board drivers](direct.md#repeat-on-the-prepared-cloud-host) built, use

```sh
source .deps/zed-host/activate
export ALBATROSS_CLOCK_BUILD="$PWD/build/cloud-board" ALBATROSS_CLOCK_TIMEOUT=180
mkdir -p runs
out=$(mktemp -d "$PWD/runs/irq.XXXXXXXX")
python3 tools/irq_alignment.py --output "$out/study"
python3 tools/irq_alignment.py --verify "$out/study"
```

The runner pins itself and its children to the first allowed logical CPU. Wall time is excluded. No emulator, firmware or default sync setting changes.
