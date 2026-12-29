# How fast is the virtual ARM?

**On this laptop the stock register-polling loop delivered a median 1.203 million guest instructions per wall second.** Changing the workload changes the answer by orders of magnitude.

| One emulated Cortex-A9 | Sample 1 | Sample 2 | Sample 3 | Median |
|---|---:|---:|---:|---:|
| Isolated NOP and branch | 468.437 M/s | 669.329 M/s | 669.516 M/s | 669.329 M/s |
| Same loop with SystemC attached | 28.757 M/s | 27.960 M/s | 28.967 M/s | 28.757 M/s |
| Stock AXI switch polling with SystemC | 1.203 M/s | 1.272 M/s | 1.182 M/s | 1.203 M/s |

The observations survived the server restart. [All nine raw measurements](evidence/cpu.json) include sampled PCs, monotonic durations and counter deltas. They are separate from the [Level 0 test](level0.md). No guest performance ceiling has been set.

## What was counted

[The observer](../tools/cpu-observe.py) starts QEMU 10.2.4 with one verified Cortex-A9, `-icount shift=0,align=off,sleep=off` and a local QMP socket. Each case gets a fresh process, 0.2 s warmup, a stop, a counter reading, a timed resume of approximately 0.5 s, a stop and a second reading. The rate is the difference of `query-replay.icount` divided by host elapsed time around resume and stop. Replay mode must be `none`. The three cases are interleaved over three repetitions. Host scheduling, stop latency and thermal state affect the results.

For the spin loop, disassembly of the unchanged lab VGA fixture shows `nop` at `0x1001c8` and a branch back to it at `0x1001cc`. The observer starts directly there. No VGA initialization or transfer is part of that number. The coupled case uses the lab's existing ARM entry, DTB, SystemC platform and 1,000 ns synchronization quantum. The polling case boots the lab's original `example_blink.c`. The observer checks exact ELF hashes, requires spin PCs in the two-instruction loop and checks the polling PC against `0x100164–0x10019c`. All six polling endpoints landed at `0x100168`.

These are rates from QEMU's guest instruction counter. A translated NOP loop is exceptionally cheap. A remote peripheral read waits on another process. Neither result predicts physical Cortex-A9 cycles, cache behavior, STM32 execution or the cost of a future estimator. The Level 0 echo loop itself disassembles to just `ldr / dmb / str / dsb / b` starting at `0x10011c`. It spends most of its simulated interval waiting on the first instruction.

## Repeat locally

```bash
python3 tools/cpu-observe.py --build build/native
arm-none-eabi-objdump -d build/native/board/blink.elf
arm-none-eabi-objdump -d build/native/board/level0/echo.elf
```

The observer compiles the VGA fixture in a temporary directory, starts each process group locally and cleans up after itself. A toolchain change that alters the ELF requires a fresh disassembly review before using the PC checks.
