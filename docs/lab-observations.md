# Virtual ZedBoard Lab observations · 2026-12-26

**Follow-up, 27 December.** The [clock study](clock.md) captured both orderings, isolated the last 12 instructions before idle and found a second race at the synchronization reply. A separate paired emulator now reproduces the diagnostic under load. The observations below describe the unchanged upstream path.

**The ARM path can return a signal. It can also return two different timestamps for the same interrupt.** The difference reaches guest code. These historical measurements come entirely from the upstream lab's existing diagnostics. The later [Level 0 experiment](level0.md) uses a blocking echo without interrupts. Its result leaves this interrupt discrepancy open.

## Reproduce from ALBATROSS

Use the lab source at [141b98a1194f454abf54e057d19d16ea11561d5f](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/tree/141b98a1194f454abf54e057d19d16ea11561d5f) with its pinned dependencies already bootstrapped. The [build script](../tools/build-lab.sh) defaults to the sibling checkout. Set `VZLAB_ROOT` to an alternate checkout before the first configure. Moving the source requires a fresh build directory.

```bash
./tools/build-lab.sh
export PATH=/usr/bin:/bin:/usr/local/bin PYTHONDONTWRITEBYTECODE=1
build/zedboard/vzlabctl --launch-info
ctest --test-dir build/zedboard -j4 --no-tests=error --output-on-failure \
  -R '^(integration\.trace-and-construction-order|plugin\.feedback|vhdl\.feedback|arm\.boot|arm\.paired-firmware|linux\.boot|user_fw\.bare-custom-rtl)$'
```

The build used Fedora 44 x86-64, GNU C++ 16.2.1, CMake 4.3.0, SystemC 3.0.2, Verilator 5.052 and ARM GCC 15.2.0. The release build resolved files for all eight advertised launch profiles. The seven selected diagnostics passed in 5.93 s total. This selection covers trace order, plugin and VHDL feedback, direct and supervised ARM boot, Linux boot and a custom bare-metal round trip. It does not exercise every profile.

- The upstream `user_fw.bare-custom-rtl` fixture sends switches `0x2a` and buttons `0x03` through the controller. Its ARM program reads the custom AXI-Lite peripheral and returns `0x29` on LED signal 18. This checks the communication path. The sender polls the result without imposing an exact tick.
- In `linux.boot`, one virtual A9 ran the lab's Linux guest, including eight interrupts. The checker saw the startup marker after 2.463335415 wall seconds. The resume snapshot was 13,001 ps and the next status snapshot after the marker was 23,558,490,000 ps. That gives a **rough startup ratio of 0.0096×** (23.56 ms of SystemC time over about 2.46 s). Status polling brackets the marker loosely and another test ran concurrently. This number cannot predict steady flight throughput, guest instruction rate or isolated bare-metal performance.

## The first observable split

The upstream `arm.paired-firmware` test cold-starts three pairs. In order, the first run's three sessions reported `0x681`, `0x681` and `0x67f` in the wait-for-interrupt case. The first direct `arm.boot` reported `0x681`. To separate the supervisor from the experiment, run both upstream tests serially in fresh directories. The particular distribution can change on each invocation.

```bash
out=$(mktemp -d "$PWD/build/arm-observations.XXXXXXXX")
for i in 1 2 3; do
  VZLAB_ARM_TEST_OUTPUT="$out/$i" ctest --test-dir build/zedboard -j1 \
    --no-tests=error --output-on-failure -R '^(arm\.paired-firmware|arm\.boot)$'
done
sha256sum "$out"/*/{paired/firmware/sessions/*,boot/good}/{bus,uart}.log
grep -H 'mode=00000002' "$out"/*/{paired/firmware/sessions/*,boot/good}/uart.log
```

Including the initial run and three follow-up invocations, the 12 supervised boots yielded three A and nine B observations. The four direct boots yielded one A and three B observations. Direct boot uses `tests/arm/entry.cpp` without `vzlabctl`. Both values therefore occurred even when the supervisor was absent.

| Observation | A | B |
|---|---:|---:|
| Compute / poll ISR tick | 0x265 / 0x453 | 0x265 / 0x453 |
| WFI interrupt asserted in SystemC | 15,760,000 ps | 15,760,000 ps |
| Interrupt packet timestamp | 16,760 ns | 16,760 ns |
| QEMU IRQ receipt / exception entry | 17,014 ns | 17,002 ns |
| Interrupted program counter | 0x1001ec | 0x1001ec |
| Bus transaction 247, read at 0x43c00024 | 17,040,000 ps | 17,020,000 ps |
| Value read by guest and printed on UART | 0x681 | 0x67f |

The first differing bus record is the interrupt handler's time register read. That is a **two-tick difference at 100 MHz**. The test checks functional progress, so both results satisfy its assertions. Full raw hashes from the two observations follow.

```text
A  bus   a0559ab696e2eead26a3aca2d48368041db7beed8774e3af7a90a4f4ebc4b3f0
B  bus   2d4036c22e78d25cb590b3b3bc822cc0f6fb9561e4b0bead1dec16eca932c28d
A  UART  12fbbe3f70348b1d5038fc8abe189b2b9d7ac4d8276cecec8614f8bdb34014cf
B  UART  396193089705600012bb1c2686001e10f3a55f45f2b349b0099a5acf65b07e6c
```

Local copies are under `build/lab-observations/` in this workspace. The initial paired logs are under `paired-20261226/sessions/` with generations `6920794266771172874`, `15575461069843760692` and `4224463548101854005`. The initial direct logs are under `direct-20261226/`, the serial repeats under `observe-1/` through `observe-3/`. These are disposable build outputs. The measurements above survive a clean build.

## Where to investigate

1. The lab's `firmware/phase2a/main.c:11-34` reads the PL counter after IRQ entry and MMIO transport. The firmware disassembly shows `wfi` at `0x1001e8`, immediately before the recorded PC. Its time read can influence guest decisions.
2. `src/arm/platform.cpp:275-276` logs the SystemC assertion using the kernel time. In the pinned libsystemctlm-soc, `libremote-port/remote-port-tlm-wires.cc:142-156` timestamps the packet from the synchronization object's current time, which includes the TLM local offset. The observed 1,000 ns difference between these timestamps is identical in A and B. These are distinct clocks.
3. In the patched QEMU source, `hw/core/remote-port-gpio.c:67-81` records receipt **before** calling `qemu_set_irq`. QEMU time already differs there by 12 ns. The recorded entry times match their respective receipts. Debugging just the handler or removing host timestamps from the log would miss the divergence.
4. `src/control/arm_pair.cpp:54-59` and `tests/arm/boot.py` use a 1,000 ns quantum and `-icount shift=0,align=off,sleep=off`. With an idle CPU, `accel/tcg/icount-common.c:336-369` can advance the virtual clock to the next timer. `hw/core/remote-port.c:269-295,730-748,825-860` handles periodic synchronization and packet reception from multiple execution contexts. The ordering of clock advance and incoming wire dispatch is the leading question. The precise cause is unproven.

**Next investigation.** Record the order of idle clock advances, sync requests and responses, and the incoming IRQ packet under the same firmware. Keep separate traces for kernel time, TLM offset and guest time. Check whether the first discrepancy precedes WFI. Preserve the observed counter in replay comparisons.

The current ARM worker accepts switch/button input at its current time plus one picosecond and rejects the PL-only step and advance commands (`src/arm/worker.cpp:532-539,625`). Polling and pausing through the CLI cannot guarantee a common simulation horizon. Any proposed integration must make the chosen synchronization boundary explicit and verify what the guest can observe on both sides.
