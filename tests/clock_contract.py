"""Clock evidence integrity and optional paired hardware regression. No synthetic load."""
import os
from pathlib import Path
import shutil
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
os.environ['ALBATROSS_CLOCK_BUILD'] = sys.argv[2]
from tools import clock_diff
from tools.clock_study import (IRQ_STOP, QEMU, audit, check, compare, hardware, invoke,
                               propose_interval, reference_match, simulated)


def rejects(fun):
    try:
        fun()
    except ValueError:
        return
    raise AssertionError('Accepted corrupted evidence')


def contract(tmp):
    source = ROOT / 'docs/evidence/clock/reference-10ns'
    target = tmp / 'copy'
    shutil.copytree(source, target)

    def verify():
        return simulated(audit(target, 10, IRQ_STOP))

    baseline = verify()
    compare(source, target)
    check(propose_interval(target, baseline) == {'candidate_ns': 3990, 'gaps_ns': [3990, 3990]},
          'Check time from GP0 completion to the next independent IRQ')
    for name, old, new in [
        ('qemu.log', 'pl_ns=4960', 'pl_ns=4959'),
        ('qemu.log', 'raw_qemu_ns=4960', 'raw_qemu_ns=4959'),
        ('qemu.log', 'ENTRY qemu_ns=4960', 'ENTRY qemu_ns=4961'),
        ('qemu.log', 'ALB STOP ns=25000', 'ALB STOP ns=25001'),
        ('bus.log', ' n=23 ', ' n=22 '),
        ('bus.log', 'data=1cb ', 'data=1cc '),
        ('bus.log', 'status=1', 'status=0'),
        ('bus.log.clock', 'SYNC 10 10000\n', ''),
        ('bus.log.clock', 'GP0 383 400000', 'GP0 383 401000'),
        ('bus.log.clock', 'SYNC 25000 25000000\n', ''),
        ('uart.log', '000005b9', '000005ba'),
        ('uart.log', 'gic_id=0000003d', 'gic_id=0000003e'),
        ('worker.log', 'wait_ns=3802', 'wait_ns=3803'),
    ]:
        path = target / name
        text = path.read_text()
        check(old in text, f'Stale mutation for {name}')
        path.write_text(text.replace(old, new, 1))
        if new == 'ENTRY qemu_ns=4961':
            # A plausible one-nanosecond shift still has to fail replay.
            verify()
            rejects(lambda: compare(source, target))
        else:
            rejects(verify)
        path.write_text(text)
    rejects(lambda: audit(target, 20, IRQ_STOP))
    rejects(lambda: audit(target, 10, IRQ_STOP + 1))
    worker = target / 'worker.log'
    worker.write_text(worker.read_text().split('wall_ns=')[0] + 'wall_ns=7\n')
    check(baseline == verify(), 'Host duration leaked into the simulation')
    compare(source, target)


def live(tmp):
    if not (QEMU / 'qemu-clock').exists():
        print('Build with tools/build-clock.sh to enable the paired clock regression')
        sys.exit(77)
    first = tmp / 'fine'
    invoke(first, QEMU / 'qemu-clock', hardware(tmp, 10), 10)
    fine = simulated(audit(first, 10, IRQ_STOP))
    compare(ROOT / 'docs/evidence/clock/reference-10ns', first)
    candidate = propose_interval(first, fine)['candidate_ns']
    for q in (10, candidate, candidate + 1):
        folder = tmp / str(q)
        invoke(folder, QEMU / 'qemu-clock-trace', hardware(tmp, q), q, stretch=True)
        stats = simulated(audit(folder, q, IRQ_STOP, probes=True))
        if q == 10:
            compare(first, folder)
        check(reference_match(first, folder, fine, stats) == (q != candidate + 1),
              'The adjacent interval should expose a different guest execution')
    # A different request time and interrupted PC can hide behind the same returned value.
    streams = clock_diff.compare(tmp / str(candidate), tmp / str(candidate + 1))['streams']
    entry = streams['IRQ entries']
    check(entry['status'] == 'changed' and 'interrupted_pc=1002fc' in entry['left'] and
          'interrupted_pc=100300' in entry['right'], 'Missed the first interrupted instruction')
    check(streams['GP0 transfers']['prefix'] == 22 and
          streams['bus.log']['prefix'] > 26 and streams['uart.log']['prefix'] == 2,
          'Request, completion and guest evidence should diverge separately')
    # The first MMIO request starts at 383 ns and ends at 400 ns.
    crossing = tmp / 'straddle'
    rejects(lambda: invoke(crossing, QEMU / 'qemu-clock', hardware(tmp, 10), 10, 390))
    check('Invalid GP0 service time' in (crossing / 'worker.log').read_text(),
          'Expected a rejection of the transfer across the stop time')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='clock-test-') as name:
        {'contract': contract, 'live': live}[sys.argv[1]](Path(name))
