#!/usr/bin/env python3
"""Measure raw QEMU instruction counts on two existing lab fixtures. Never a level gate."""
import argparse
from contextlib import ExitStack
from hashlib import sha256
import json
from pathlib import Path
import re
import socket
from statistics import median
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from board.probe import start  # same Linux child lifetime and teardown as the instrument

# Addresses and firmware identities verified by disassembly in docs/cpu.md.
NOP_PC = 0x1001C8
VGA_SHA = "239bd927c0e68e6af853627c90a9440aeaf9ac1e47ed3063d601fec89a2bf06f"
BLINK_SHA = "3078cfab94c847236b5b02f74226ebc68d3856aceb03f33abc1ee8113359c38f"
CASES = ("isolated_loop", "coupled_loop", "coupled_blink")


def check_elf(path, expected):
    if sha256(path.read_bytes()).hexdigest() != expected:
        raise RuntimeError(f"Unknown ELF {path}. Review the disassembly before measuring.")


def cache(build, key):
    for line in (build / 'CMakeCache.txt').read_text().splitlines():
        if line.startswith(key + ':'):
            return Path(line.split('=', 1)[1]).resolve()
    raise ValueError(f"{key} is missing from {build}/CMakeCache.txt")


def build_vga(lab, out, elf):
    template = lab / "firmware/template"
    subprocess.run([cache(out, 'ARM_GCC'), '-mcpu=cortex-a9', '-marm', '-mfloat-abi=soft',
                    '-O2', '-ffreestanding', '-fno-builtin', '-nostdlib', '-Wall', '-Wextra',
                    '-Werror', '-I', template, template / 'start.S',
                    lab / 'tests/vga/fixtures/arm_fast160/arm_vga_fw.c',
                    '-T', template / 'link.ld', '-Wl,--build-id=none,-z,max-page-size=4096',
                    '-lgcc', '-o', elf],
                   check=True, timeout=20)
    check_elf(elf, VGA_SHA)


def connect_qmp(stack, monitor, sim, deadline):
    # bind creates the pathname before listen can accept connections.
    while sim.poll() is None and time.monotonic() < deadline:
        sock = socket.socket(socket.AF_UNIX)
        try:
            sock.settimeout(4)
            sock.connect(str(monitor))
        except (FileNotFoundError, ConnectionRefusedError):
            sock.close()
            time.sleep(.001)
            continue
        except BaseException:
            sock.close()
            raise
        stack.enter_context(sock)
        return stack.enter_context(sock.makefile('rwb'))
    raise RuntimeError('QMP startup failed')


def qmp(stream, command, **arguments):
    stream.write(json.dumps(dict(execute=command, arguments=arguments)).encode() + b'\n')
    stream.flush()
    while True:
        response = json.loads(stream.readline(65536))
        if 'error' in response:
            raise RuntimeError(response['error'])
        if 'event' not in response:
            return response['return']


def sample(stream, blink):
    if qmp(stream, 'query-status')['running']:
        raise RuntimeError("CPU still running while sampling")
    raw = qmp(stream, 'query-replay')
    regs = qmp(stream, 'human-monitor-command', **{'command-line': 'info registers'})
    pc = int(re.search(r'\bR15=([0-9a-fA-F]+)', regs).group(1), 16)
    if blink:
        valid = 0x100164 <= pc <= 0x10019c
    else:
        valid = pc in (NOP_PC, NOP_PC + 4)
    if not valid or raw['mode'] != 'none':
        raise RuntimeError(f"Unexpected PC or replay mode: {pc:#x}, {raw['mode']}")
    return {'pc': hex(pc), 'icount': raw['icount']}


def observe(case, qemu, out, vga, blink_elf):
    coupled = case != 'isolated_loop'
    blink = case == 'coupled_blink'
    with tempfile.TemporaryDirectory(prefix='alc-', dir='/tmp') as tmp, ExitStack() as stack:
        monitor = Path(tmp) / 'qmp.sock'
        rp = Path(tmp) / 'qemu-rport-_amba_cosim@0'
        cmd = [qemu, '-S', '-m', '128M', '-smp', '1', '-display', 'none', '-nic', 'none',
               '-serial', 'none', '-monitor', 'none', '-icount', 'shift=0,align=off,sleep=off',
               '-qmp', f'unix:{monitor},server=on,wait=off']
        if coupled:
            cmd += ['-M', 'arm-generic-fdt,linux=off,ignore-mem-tx-failures=off',
                    '-hw-dtb', out / 'arm_generated/hardware.dtb', '-machine-path', tmp,
                    '-sync-quantum', '1000', '-global', 'xilinx-zynq_slcr.vzlab-fixed-fclk=on']
        else:
            cmd += ['-M', 'none', '-cpu', 'cortex-a9']
        if blink:
            cmd += ['-kernel', blink_elf]
        else:
            # Load the unchanged VGA fixture and select its spin-loop entry, skipping
            # device initialization. This does not claim that its VGA tests ran.
            cmd += ['-device', f'loader,file={vga}', '-device', f'loader,addr={NOP_PC},cpu-num=0']

        sim = start(stack, cmd, stdin=subprocess.DEVNULL)
        deadline = time.monotonic() + 8
        worker = None
        while not monitor.is_socket() or (coupled and worker is None):
            if time.monotonic() > deadline or sim.poll() is not None:
                raise RuntimeError("QEMU failed to start")
            if coupled and worker is None and rp.is_socket():
                worker = start(stack, [out / 'vzlab-arm-entry', out / 'vzlab_arm_native.so', rp, ''],
                               stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)
            time.sleep(.005)
        stream = connect_qmp(stack, monitor, sim, deadline)
        version = json.loads(stream.readline(65536))['QMP']['version']['qemu']
        qmp(stream, 'qmp_capabilities')
        cpus = qmp(stream, 'query-cpus-fast')
        if len(cpus) != 1 or cpus[0]['qom-type'] != 'cortex-a9-arm-cpu':
            raise RuntimeError(f"Incorrect CPU configuration: {cpus}")
        qmp(stream, 'cont')
        time.sleep(.2)
        qmp(stream, 'stop')
        before = sample(stream, blink)
        begin = time.monotonic_ns()
        qmp(stream, 'cont')
        time.sleep(.5)
        qmp(stream, 'stop')
        wall_ns = time.monotonic_ns() - begin
        after = sample(stream, blink)
        delta = after['icount'] - before['icount']
        if delta <= 0 or (worker and worker.poll() is not None):
            raise RuntimeError("No guest progress or lost SystemC peer")
        return dict(case=case, qemu=version, before=before, after=after, wall_ns=wall_ns,
                    guest_icount=delta, icount_per_second=delta*1e9/wall_ns)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, default=ROOT / 'build/native')
    parser.add_argument('--verify-only', action='store_true',
                        help='check both benchmark ELF identities without starting QEMU')
    args = parser.parse_args()
    build = args.build.resolve()
    lab = cache(build, 'ALBATROSS_LAB')
    out = cache(build, 'ALBATROSS_LAB_BUILD')
    qemu = lab / '.deps/phase2a/install/qemu/bin/qemu-system-aarch64'
    blink = build / 'board/blink.elf'
    check_elf(blink, BLINK_SHA)
    with tempfile.TemporaryDirectory(prefix='alc-', dir='/tmp') as tmp:
        vga = Path(tmp) / 'vga.elf'
        build_vga(lab, out, vga)
        if args.verify_only:
            print(f'{BLINK_SHA}  blink.elf\n{VGA_SHA}  vga.elf')
            return
        samples = [observe(case, qemu, out, vga, blink) for _ in range(3) for case in CASES]
    rates = {case: median(s['icount_per_second'] for s in samples if s['case'] == case)
             for case in CASES}
    print(json.dumps(dict(median_icount_per_second=rates, samples=samples), indent=2))


if __name__ == '__main__':
    main()
