#!/usr/bin/env python3
"""Pair the lab's QEMU with the stock or Level 0 SystemC instrument."""
import argparse
import contextlib
import ctypes
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time


def start(stack, command, *, stdin=None, stdout=None, stderr=None, env=None):
    # This launcher is single-threaded. Reap children normally, including on
    # SIGTERM. A forced launcher death must not leave an orphaned emulator.
    parent = os.getpid()
    prctl = ctypes.CDLL(None).prctl

    def guard():
        if prctl(1, signal.SIGKILL, 0, 0, 0) != 0 or os.getppid() != parent:
            os._exit(127)  # PR_SET_PDEATHSIG, Linux only

    child = subprocess.Popen(command, stdin=stdin, stdout=stdout, stderr=stderr, env=env, preexec_fn=guard)

    def shutdown():
        if child.poll() is None:
            child.terminate()
            try:
                child.wait(timeout=2)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()

    stack.callback(shutdown)
    return child


def run(build, mode):
    cache = (build / 'CMakeCache.txt').read_text().splitlines()
    paths = {s.split(':')[0]: Path(s.split('=', 1)[1]).resolve() for s in cache
             if s.startswith(('ALBATROSS_LAB:', 'ALBATROSS_LAB_BUILD:'))}
    lab = paths['ALBATROSS_LAB']
    out = paths['ALBATROSS_LAB_BUILD']
    instrument = build / 'board/albatross-board'
    firmware = build / 'board/blink.elf'
    qemu = lab / '.deps/phase2a/install/qemu/bin/qemu-system-aarch64'
    dtb = out / 'arm_generated/hardware.dtb'
    model = out / 'vzlab_arm_native.so'
    if mode != 'blink':
        firmware = build / 'board/level0/echo.elf'
        model = build / 'board/liblevel0-rtl.so'
    for path in (instrument, firmware, qemu, dtb, model):
        if not path.is_file():
            raise FileNotFoundError(f'Missing {path}. Build the full lab and albatross-board first.')

    stopping = False

    def stop(_signal, _frame):
        nonlocal stopping
        stopping = True

    for sig in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
        signal.signal(sig, stop)

    with tempfile.TemporaryDirectory(prefix='alb-', dir='/tmp') as tmp, contextlib.ExitStack() as stack:
        endpoint = Path(tmp) / 'qemu-rport-_amba_cosim@0'
        sim = start(stack, [
            qemu, '-M', 'arm-generic-fdt,linux=off,ignore-mem-tx-failures=off',
            '-smp', '1', '-m', '128M', '-hw-dtb', dtb, '-kernel', firmware,
            '-display', 'none', '-serial', 'stdio', '-monitor', 'none', '-nic', 'none',
            '-machine-path', tmp, '-sync-quantum', '1000',
            '-icount', 'shift=0,align=off,sleep=off',
            '-global', 'xilinx-zynq_slcr.vzlab-fixed-fclk=on',
        ], stdin=subprocess.DEVNULL, stdout=sys.stderr)
        deadline = time.monotonic() + 10
        while not endpoint.is_socket():
            if stopping:
                return 130
            if sim.poll() is not None or time.monotonic() > deadline:
                raise RuntimeError('QEMU startup failed or Remote-Port socket did not appear')
            time.sleep(.005)

        worker = start(stack, [instrument, endpoint, model] + ([] if mode == 'blink' else [mode]))
        while not stopping:
            try:
                status = worker.wait(timeout=.1)
            except subprocess.TimeoutExpired:
                if sim.poll() not in (None, 0):
                    raise RuntimeError(f'QEMU exited early ({sim.returncode})')
                continue
            if status or mode == 'blink':
                return status
            # Let Remote-Port report the normalized VM clock on disconnect.
            try:
                return sim.wait(timeout=2)
            except subprocess.TimeoutExpired as exc:
                raise RuntimeError('QEMU did not exit on disconnect') from exc
        return 130


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, required=True, help='ALBATROSS CMake build directory')
    parser.add_argument('--mode', choices=['blink', 'echo', 'continuous'], default='blink')
    args = parser.parse_args()
    try:
        sys.exit(run(args.build.resolve(), args.mode))
    except (OSError, KeyError, RuntimeError) as error:
        sys.exit(f'board probe: {error}')
