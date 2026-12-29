"""Short live checks of the held AXI request and the board-to-world handshake."""
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time
import threading
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
os.environ['ALBATROSS_CLOCK_BUILD'] = sys.argv[1]
from tools.lockstep import (EMU, WORLD, WINDOW, check_tape, clock, equivalent, inspect_windows, run_case)
from tools.clock_study import check
from tools.accelerate import DIRECT, compare_case


def rejects(fn):
    try:
        fn()
    except ValueError:
        return
    raise AssertionError('Accepted a broken window')


def live(tmp, direct):
    emulator = DIRECT['emulator'] if direct else EMU

    def invoke(path, dtb, q=1000, horizon=25000, **options):
        clock.invoke(path, emulator, dtb, q, horizon, pins=True,
                     direct=DIRECT['direct'] if direct else None, **options)

    # Hold a write after address/data acceptance and before response.
    path = tmp/'pins'
    observed = []

    def step(i, ns, row):
        if ns == 530:
            check(row.endswith('aw=1 w=1 b=0'), 'Missed first write')
            before = (path/'qemu.log').read_bytes()
            time.sleep(.025)
            check(before == (path/'qemu.log').read_bytes(), 'Guest advanced during the hold')
        observed.append(ns)

    dtb = clock.hardware(tmp, 10)
    invoke(path, dtb, 10, period=10, step=step)
    check(observed == list(range(10, 25001, 10)), 'Unexpected world sequence')
    stats = clock.audit(path, 10, 25000, period=10)
    report = inspect_windows(path, stats, 10)
    check(report['held_writes'] == 32 and report['held_reads'] == 152, 'Partial handshake coverage')
    clock.compare(ROOT/'docs/evidence/clock/reference-10ns', path)
    if not direct and len(os.sched_getaffinity(0)) > 1:
        shared = tmp/'shared'
        # Force the startup ordering that can occur on one logical CPU.
        # The coordinator must service the first hold before cont returns.
        first_window = threading.Event()
        qmp = clock.FIXTURE['qmp']

        def delayed_cont(stream, command):
            answer = qmp(stream, command)
            if command == 'cont':
                check(first_window.wait(2), 'Coordinator blocked behind the QMP reply')
            return answer

        with patch.dict(clock.FIXTURE, qmp=delayed_cont):
            invoke(shared, dtb, 10, period=10, step=lambda *_: first_window.set(),
                   shared_cpu=min(os.sched_getaffinity(0)))
        inspect_windows(shared, clock.audit(shared, 10, 25000, period=10), 10)
        compare_case(path, shared)
    for file, old, new in [
        ('worker.log', 'aw=1 w=1 b=0', 'aw=2 w=1 b=0'),
        ('worker.log', 'WINDOW 53 530', 'WINDOW 52 520'),
        ('worker.log', 'issued=8 done=7', 'issued=8 done=8'),
        ('qemu.log', 'id=53 ns=530', 'id=53 ns=531'),
        ('qemu.log', 'ALB WINDOW id=40 ', 'REMOVED ') ]:
        f = path/file
        original = f.read_text()
        check(old in original, f'Missing corruption target {old}')
        f.write_text(original.replace(old, new, 1))
        rejects(lambda: inspect_windows(path, stats, 10))
        f.write_text(original)

    # Deliver a genuine stale release packet to the live kernel owner.
    pair = socket.socketpair

    class Stale(socket.socket):
        def sendall(self, data):
            super().sendall(b'RESUME 52 520' if data == b'RESUME 53 530' else data)

    def wrong_pair(**kwargs):
        a, b = pair(**kwargs)
        return Stale(fileno=a.detach()), b

    stale = tmp/'stale'
    with patch.object(socket, 'socketpair', wrong_pair):
        rejects(lambda: invoke(stale, dtb, 10, period=10, step=lambda *_: None))
    log = (stale/'worker.log').read_text()
    check('world release' in log + (stale/'qemu.log').read_text() and 'WINDOW 54 ' not in log,
          'Stale release did not halt the board')

    # A new sync at a different phase can itself expose an IRQ earlier.
    # This fixture must report the changed observation even with a guest PASS.
    base, changed = tmp/'base', tmp/'different'
    invoke(base, clock.DTB)
    clock.audit(base, 1000, 25000)
    invoke(changed, clock.DTB, period=10, step=lambda *_: None)
    clock.audit(changed, 1000, 25000, period=10)
    rejects(lambda: equivalent(base, changed, 10))

    subprocess.run([WORLD, '--record', tmp/'source.alb'], check=True)
    (tmp/'sleep').mkdir()
    run_case(tmp, 'sleep', 'stepped', ('irq', 1000, 2*WINDOW, WINDOW), **(DIRECT if direct else {}))
    result = tmp/'sleep/stepped'
    stats = clock.audit(result, 1000, 2*WINDOW, period=WINDOW)
    inspect_windows(result, stats, WINDOW)
    check_tape(tmp/'source.alb', result/'world.alb', 2)
    subprocess.run([WORLD, '--check', result/'world.alb'], check=True)
    if direct:
        # An access crossing a terminal stop cannot be suspended indefinitely.
        rejects(lambda: invoke(tmp/'crossing', dtb, 10, 390))
        check('No AXI completion' in (tmp/'crossing/qemu.log').read_text(), 'Expected terminal failure')
        # Reject changes even when both sets of logs are individually plausible.
        for q in (10, 257, 1000):
            board = clock.hardware(tmp, q)
            ref, other = tmp/f'ref-{q}', tmp/f'direct-{q}'
            clock.invoke(ref, EMU, board, q, pins=True)
            invoke(other, board, q)
            for p in (ref, other):
                clock.audit(p, q, 25000)
            compare_case(ref, other)
            uart = other/'uart.log'
            uart.write_bytes(uart.read_bytes() + b'!')
            rejects(lambda: compare_case(ref, other))


if __name__ == '__main__':
    direct = sys.argv[2:] == ['direct']
    if not EMU.exists() or (direct and not DIRECT['emulator'].exists()):
        print('Build the optional clock emulators with tools/build-clock.sh and --direct')
        sys.exit(77)
    with tempfile.TemporaryDirectory(prefix='lockstep-') as name:
        live(Path(name), direct)
