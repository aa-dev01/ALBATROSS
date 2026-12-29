#!/usr/bin/env python3
"""Compare uninterrupted GP0 execution with the same boot held at world boundaries."""
import argparse
from collections import Counter
from contextlib import ExitStack
import json
from math import ceil
from pathlib import Path
import re
import shutil
from statistics import median
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools import clock_study as clock
from tools.clock_study import check, digest, WINDOW
from tools.level0 import Link, busy_workers, cpu_snapshot, load_report

WORLD = clock.BUILD / 'albatross'
EMU = clock.QEMU / 'qemu-clock'
MODES = ('continuous', 'stepped', 'loaded')


def workloads(count):
    # The 1 ns case deliberately steps *inside* the clock cycle.
    # No aircraft physics is advanced in that sub-cycle experiment.
    return {'microscope': ('irq', 1, 25_000, 1),
            'sleep': ('irq', 1000, 4*WINDOW, WINDOW),
            'poll': ('poll', 1000, 4*WINDOW, WINDOW),
            'compute': ('spin', 1000, count*WINDOW, WINDOW)}


def identities(root, *, emulator=EMU, direct=None):
    files = [WORLD, emulator, direct or clock.ENTRY, clock.FW, clock.RTL, clock.DTB, clock.BUILD/'board/blink.elf',
             root/'spin.elf', root/'source.alb', root/'interval-1.dtb', ROOT/'board/clock/windows.patch']
    if direct:
        files += [ROOT/'board/clock'/name for name in ('direct.h', 'direct.patch', 'direct.cpp', 'profile.hpp')]
    return {f.name: digest(f) for f in files}


def run_case(root, label, mode, workload, *, emulator=EMU, direct=None, all_edges=False, profile=False):
    work, q, stop, period = workload
    if mode == 'continuous':
        period = 0
    folder = root / label / mode
    tape = folder / 'world.alb'
    count = stop // WINDOW
    with ExitStack() as stack:
        world = None
        durations = []
        if period == WINDOW:
            log = stack.enter_context((folder.parent / (mode + '-world.log')).open('xb'))
            world = Link(stack, [WORLD, '--window-world', root/'source.alb', tape, str(count)], log)
            check(world.receive() == f'READY {count} {WINDOW}', 'World startup failed')

        def step(i, ns, _row):
            if world:
                check(world.receive(f'STEP {i} {ns}') == f'DONE {i} {ns}', 'World release mismatch')
                durations.append(time.monotonic_ns() - begin)
                if i % 25 == 0:
                    print(f'  {i}/{count} world ticks', flush=True)

        print(f'{label} / {mode}', flush=True)
        begin = time.monotonic_ns()
        clock.invoke(folder, emulator, clock.hardware(root, q), q, stop, work=work,
                     loop=root/'spin.elf', period=period, step=step, pins=True, direct=direct,
                     all_edges=all_edges, profile=profile)
        if world:
            check(world.receive('SAVE') == f'SAVED {count}', 'Incomplete recording')
            world.finish()
        elapsed = time.monotonic_ns() - begin
    (folder/'elapsed.json').write_text(json.dumps(dict(total_ns=elapsed, releases_ns=durations))+'\n')


def capture(root, count, source, *, emulator=EMU, direct=None):
    root.mkdir(parents=True)
    fixtures = clock.FIXTURE
    fixtures['build_vga'](clock.LAB, clock.OUT, root/'spin.elf')
    fixtures['check_elf'](clock.BUILD/'board/blink.elf', fixtures['BLINK_SHA'])
    clock.hardware(root, 1)
    if source:
        shutil.copyfile(source, root/'source.alb')
    else:
        subprocess.run([WORLD, '--record', root/'source.alb'], check=True)
    subprocess.run([WORLD, '--check', root/'source.alb'], check=True)
    check(len((root/'source.alb').read_bytes().splitlines()) >= max(count, 4)+2, 'Source too short')
    metadata = dict(steps=count, sha256=identities(root, emulator=emulator, direct=direct), load={})
    for label in workloads(count):
        (root/label).mkdir()
    for mode in MODES:
        with ExitStack() as stack:
            workers = busy_workers(stack) if mode == 'loaded' else []
            before = cpu_snapshot(workers)
            for label, workload in workloads(count).items():
                run_case(root, label, mode, workload, emulator=emulator, direct=direct)
            load = load_report(before, cpu_snapshot(workers))
            check(all(t > 0 for t in load['worker_cpu_seconds']), 'Inactive background load')
            metadata['load'][mode] = load
            (root/'capture.json').write_text(json.dumps(metadata, indent=2)+'\n')


def messages(folder):
    worker = (folder/'worker.log').read_text().splitlines()
    qemu = (folder/'qemu.log').read_text().splitlines()
    holds = [s for s in worker if s.startswith('WINDOW ')]
    acks = [s for s in qemu if s.startswith('ALB WINDOW ')]
    pins = [s for s in worker if s.startswith('PINS ')]
    check(len(pins) == 1, 'Expected one pin report')
    return holds, acks, pins[0]


def pins_at(row):
    match = re.fullmatch(r'ar=(\d+) r=(\d+) aw=(\d+) w=(\d+) b=(\d+)', row)
    check(match, 'Malformed AXI pin report')
    return tuple(map(int, match.groups()))


def inspect_windows(folder, stats, period):
    """Independently reconstruct outstanding requests and elapsed waits at each hold."""
    holds, acks, final = messages(folder)
    check(len(holds) == len(acks) == (stats['peer_ns']//period if period else 0), 'Missing boundary')
    operations = bytearray()
    for line in clock.bus_rows(folder):
        if line.startswith('BUS '):
            check(' op=R ' in line or ' op=W ' in line, 'Invalid AXI operation')
            operations.append(' op=R ' in line)
    reads = sum(operations)
    writes = len(operations) - reads
    check(len(operations) == stats['transactions'], 'Missing transaction')
    check(pins_at(final[5:]) == (reads, reads, writes, writes, writes), 'AXI handshake count mismatch')
    info = dict(reads=reads, writes=writes)
    if not period:
        return info
    spans = ((int(start), int(end)//1000) for _, start, end in
             (row.split() for row in clock.transfer_lines(folder)))
    pending = next(spans, None)
    finished = completed_reads = elapsed = last_cpu = last_idle = 0
    last_pins = (0,)*5
    phases = Counter()
    read_holds, write_holds = set(), set()
    for i, (row, ack) in enumerate(zip(holds, acks, strict=True), 1):
        ns = i*period
        match = re.fullmatch(r'(sync|transfer|reply) issued=(\d+) done=(\d+) wait=(\d+) (.+)',
                             row.removeprefix(f'WINDOW {i} {ns} '))
        peer = re.fullmatch(r'insns=(\d+) gp0=([01])', ack.removeprefix(f'ALB WINDOW id={i} ns={ns} '))
        check(match and peer, f'Window sequence or timestamp mismatch at {i}')
        phase = match[1]
        phases[phase] += 1
        cpu = int(peer[1])
        ended_here = False
        while pending and pending[1] <= ns:
            start, end = pending
            completed_reads += operations[finished]
            elapsed += end-start
            finished += 1
            ended_here = end == ns
            pending = next(spans, None)
        active = pending is not None and pending[0] <= ns
        wait = elapsed + (ns - pending[0] if active else 0)
        expected = 'transfer' if active else 'reply' if ended_here and ns < stats['peer_ns'] else 'sync'
        check(phase == expected and int(peer[2]) == (phase != 'sync') and
              (int(match[2]), int(match[3]), int(match[4])) == (finished + active, finished, wait),
              f'In-flight transaction accounting mismatch at {i}')
        idle = ns - wait - cpu
        check(last_cpu <= cpu <= stats['insns'] and last_idle <= idle <= stats['idle_ns'],
              f'Instruction or idle accounting mismatch at {i}')
        if period == 1 and (ended_here or (active and ns > pending[0])):
            check(cpu == last_cpu and idle == last_idle, f'ARM ran inside a bus wait at {ns} ns')
        last_cpu, last_idle = cpu, idle
        ar, r, aw, w, b = pins = pins_at(match[5])
        reading = active and operations[finished]
        writing = active and not reading
        check(all(a <= z for a, z in zip(last_pins, pins)) and r == completed_reads and r+b == finished and
              0 <= ar-r <= reading and 0 <= aw-b <= writing and 0 <= w-b <= writing,
              f'Impossible pin state at {i}')
        if ar > r:
            read_holds.add(finished+1)
        if aw > b and w > b:
            write_holds.add(finished+1)
        last_pins = pins
    check(pending is None and last_cpu == stats['insns'] and last_pins == pins_at(final[5:]),
          'Incomplete terminal boundary')
    return dict(**info, phases=phases, held_reads=len(read_holds), held_writes=len(write_holds))


def equivalent(reference, folder, period):
    """Keep all original syncs, allowing additional rendezvous only on the world grid."""
    files = [p for p in clock.observations(reference) if p != 'bus.log.clock']
    check(files == [p for p in clock.observations(folder) if p != 'bus.log.clock'], 'Missing bus segment')
    for name in files:
        check((reference/name).read_bytes() == (folder/name).read_bytes(), f'Diverged in {folder/name}')
    with (reference/'bus.log.clock').open('rb') as orig, (folder/'bus.log.clock').open('rb') as run:
        wanted = next(orig, None)
        for actual in run:
            if actual == wanted:
                wanted = next(orig, None)
            else:
                check(actual.startswith(b'SYNC ') and int(actual.split()[1]) % period == 0,
                      f'{folder} expected {wanted!r}, found {actual!r}')
        check(wanted is None, 'Truncated transfer clock')


def check_tape(source, tape, count):
    rows = source.read_bytes().splitlines(keepends=True)
    expected = b''.join(rows[:count+1]) + f'END {count}\n'.encode()
    check(tape.read_bytes() == expected, 'World diverged from the input tape')


def inspect(root, read_only=False):
    meta = json.loads((root/'capture.json').read_text())
    results = {}
    check(set(meta['load']) == set(MODES), 'Incomplete batch')
    for name in ('spin.elf', 'interval-1.dtb', 'source.alb'):
        check(digest(root/name) == meta['sha256'][name], f'Changed input {name}')
    load = meta['load']['loaded']
    check(len(load['worker_cpu_seconds']) == load['load_workers'] > 0 and
          all(t > 0 for t in load['worker_cpu_seconds']), 'Missing host load')
    for label, (work, q, stop, period) in workloads(meta['steps']).items():
        cases = {}
        ref = root/label/'continuous'
        print(f'Checking {label}', flush=True)
        for mode in MODES:
            path = root/label/mode
            window = 0 if mode == 'continuous' else period
            stats = clock.audit(path, q, stop, work, period=window, read_only=read_only)
            pins = inspect_windows(path, stats, window)
            timing = json.loads((path/'elapsed.json').read_text())
            marks = timing['releases_ns']
            check(0 < stats['wall_ns'] <= timing['total_ns'] and
                  len(marks) == (stop//WINDOW if window == WINDOW else 0) and
                  all(x < y for x, y in zip([0]+marks, marks+[timing['total_ns']])), 'Invalid elapsed time')
            # Exclude only the count of inserted holds and host time.
            simulation = {k:v for k,v in clock.simulated(stats).items() if k != 'syncs'}
            if not window:
                baseline = simulation
            else:
                check(simulation == baseline, f'Clock totals diverged in {path}')
                equivalent(ref, path, period)
                if period == WINDOW:
                    check_tape(root/'source.alb', path/'world.alb', stop//WINDOW)
                if mode == 'loaded':
                    check(messages(path) == messages(root/label/'stepped'), 'Window observations changed under load')
                    clock.compare(root/label/'stepped', path)
                if label == 'microscope':
                    check((pins['held_reads'], pins['held_writes']) == (pins['reads'], pins['writes']),
                          'Not all AXI response gaps were exercised')
            files = clock.observations(path) + ['worker.log', 'qemu.log', 'elapsed.json']
            cases[mode] = dict(**pins, wall_ns=stats['wall_ns'], syncs=stats['syncs'],
                               speed=stop/stats['wall_ns'], host_elapsed_ns=timing['total_ns'],
                               instruction_rate=stats['insns'] * 1e9 / stats['wall_ns'],
                               sha256={name: digest(path/name) for name in files})
            if marks:
                cases[mode]['tape_sha256'] = digest(path/'world.alb')
                # First interval includes board launch. Keep it separate.
                intervals = sorted(b-a for a,b in zip(marks, marks[1:]))
                cases[mode]['first_release_ns'] = marks[0]
                if intervals:
                    cases[mode]['intervals_ns'] = dict(n=len(intervals), median=median(intervals),
                                                       p99=intervals[ceil(.99*len(intervals))-1],
                                                       maximum=intervals[-1])
        results[label] = dict(period_ns=period, quantum_ns=q, stats=baseline, cases=cases)
    return dict(**meta, workloads=results)


def scope_data(root, result):
    """Reduce actual handshake counts to transition times. Never invent signal levels."""
    micro = root/'microscope/stepped'
    holds, acks, _ = messages(micro)
    bus = (dict(re.findall(r'(\w+)=(\S+)', s)) for s in clock.bus_rows(micro) if s.startswith('BUS '))
    rows = []
    for line, item in zip(clock.transfer_lines(micro), bus, strict=True):
        _, start, end = line.split()
        start, end = int(start), int(end)//1000
        previous = pins_at(holds[start-2].split(' ', 7)[7])
        channels = {}
        for ns in range(start, end+1):
            pins = pins_at(holds[ns-1].split(' ', 7)[7])
            for name, old, new in zip(('AR', 'R', 'AW', 'W', 'B'), previous, pins):
                if new != old:
                    check(new == old + 1 and name not in channels, 'Duplicate channel handshake')
                    channels[name] = ns
            previous = pins
        check(set(channels) == ({'AR', 'R'} if item['op'] == 'R' else {'AW', 'W', 'B'}),
              'Missing channel handshake')
        insns = int(acks[start-1].split('insns=')[1].split()[0])
        rows.append([start, end, item['op'], item['addr'], item['data'], int(item['size']), insns, channels])
    times = {}
    for mode in ('stepped', 'loaded'):
        marks = json.loads((root/'compute'/mode/'elapsed.json').read_text())['releases_ns']
        times[mode] = [round((b-a)/1e6, 3) for a,b in zip([0]+marks, marks)]
    polling = root/'poll/stepped'
    markers = []
    for row, ack in zip(*messages(polling)[:2], strict=True):
        _, _, ns, phase, issued, done, wait, counts = row.split(' ', 7)
        markers.append(dict(ns=int(ns), phase=phase, done=int(done.split('=')[1]),
                            wait=int(wait.split('=')[1]), pins=pins_at(counts),
                            insns=int(ack.split('insns=')[1].split()[0])))
    return dict(rows=rows, times=times, compute=result['workloads']['compute']['cases'], poll=markers)


def report(root, result):
    template = Path(__file__).with_name('lockstep.html').read_text()
    payload = json.dumps(scope_data(root, result), separators=(',', ':')).replace('<', r'\u003c')
    return template.replace('/*DATA*/', payload)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument('--output', type=Path, help='Fresh run directory')
    action.add_argument('--verify', type=Path, help='Verify retained raw traces without booting the board')
    parser.add_argument('--steps', type=int, default=200, help='5 ms compute windows, 1 to 200')
    parser.add_argument('--tape', type=Path, help='Existing pilot recording, otherwise generate the demo')
    args = parser.parse_args()
    if args.verify:
        root = args.verify.resolve()
        result = inspect(root, True)
        check(result == json.loads((root/'summary.json').read_text()), 'Changed summary')
        print('Reverified all board windows and simulator recordings')
        return
    if not 1 <= args.steps <= 200:
        parser.error('Compute windows must be between 1 and 200')
    root = args.output.resolve()
    if root.exists():
        parser.error('Output directory already exists')
    capture(root, args.steps, args.tape)
    result = inspect(root)
    (root/'summary.json').write_text(json.dumps(result, indent=2)+'\n')
    (root/'scope.html').write_text(report(root, result))
    print(f'All stepped and loaded traces match uninterrupted execution. Evidence in {root}')


if __name__ == '__main__':
    main()
