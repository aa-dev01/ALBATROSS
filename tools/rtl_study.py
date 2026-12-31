"""Compare the pinned RTL with the same generated C++ linked with GCC LTO."""
import argparse
from contextlib import ExitStack
import json
import os
from pathlib import Path
import platform
from statistics import median
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools import polling, poll_scope
from tools.clock_study import check, digest

clock, ls = polling.clock, polling.ls
LTO = clock.BUILD/'board/libclock-rtl-lto.so'
PATHS = ('direct', 'lto')


def schedule():
    # Reverse the order each time, keep instrumentation out of the timings.
    for i in range(4):
        yield f'pair-{i+1}', PATHS if i%2 == 0 else PATHS[::-1]
    yield 'loaded', PATHS
    yield 'profile', PATHS[::-1]


def inputs():
    return {**polling.inputs(), **{p.name: digest(p) for p in (clock.FW, LTO, poll_scope.DIRECT)}}


def capture(root):
    root.mkdir(parents=True)
    identity = inputs()
    check(identity['blink.elf'] == clock.FIXTURE['BLINK_SHA'], 'Unknown polling ELF')
    cpus = sorted(os.sched_getaffinity(0))
    meta = dict(sha256=identity, cpus=cpus, host=platform.release(), load={})
    subprocess.run([ls.WORLD, '--record', root/'source.alb'], check=True)
    subprocess.run([ls.WORLD, '--check', root/'source.alb'], check=True)
    meta['source_sha256'] = digest(root/'source.alb')
    for name in ('systemc', *PATHS):
        (root/name).mkdir()
    ls.run_case(root, 'systemc', 'poll', polling.POLL, shared_cpu=cpus[0])
    for trial, order in schedule():
        with ExitStack() as stack:
            workers = ls.busy_workers(stack) if trial == 'loaded' else []
            before = ls.cpu_snapshot(workers)
            for name in order:
                options = polling.accelerate.DIRECT.copy()
                if trial == 'profile':
                    options['direct'] = poll_scope.DIRECT
                ls.run_case(root, name, trial, polling.POLL, **options, rtl_lto=name == 'lto')
            meta['load'][trial] = ls.load_report(before, ls.cpu_snapshot(workers))
        (root/'capture.json').write_text(json.dumps(meta, indent=2)+'\n')
    # Polling alone has no IRQ events. Also run the existing compute/poll/WFI
    # guest with both sub-cycle and ordinary world holds.
    for label in ('microscope', 'sleep'):
        for name in ('systemc', *PATHS):
            options = {} if name == 'systemc' else polling.accelerate.DIRECT
            ls.run_case(root, name, label, ls.workloads(1)[label], **options, rtl_lto=name == 'lto')
    check(inputs() == identity, 'Inputs changed during capture')


def observations(root):
    # Wall time and process logs are deliberately outside simulation equality.
    hashes = {}
    for label in ('poll', 'microscope', 'sleep'):
        folder = root/'systemc'/label
        names = clock.observations(folder)
        if label != 'microscope':
            names.append('world.alb')
        hashes[label] = {name: digest(folder/name) for name in names}
    return hashes


def inspect(root, read_only):
    meta = json.loads((root/'capture.json').read_text())
    check(meta['source_sha256'] == digest(root/'source.alb'), 'Changed pilot input')
    check(meta['sha256']['blink.elf'] == clock.FIXTURE['BLINK_SHA'], 'Unknown polling ELF')
    reference = root/'systemc/poll'
    control = polling.inspect_case(reference, reference, read_only)
    cases, profiles = {}, {}
    samples = None
    for trial, order in schedule():
        load = meta['load'][trial]
        count = max(1, len(meta['cpus'])//2) if trial == 'loaded' else 0
        check(load['load_workers'] == len(load['worker_cpu_seconds']) == count
              and all(t > 0 for t in load['worker_cpu_seconds']), 'Inconsistent load')
        cases[trial] = {}
        for name in order:
            folder = root/name/trial
            print('Checking', name, trial, flush=True)
            case = cases[trial][name] = polling.inspect_case(folder, reference, read_only)
            if trial == 'profile':
                rows = (folder/'worker.log').read_text().splitlines()
                profiles[name] = poll_scope.breakdown(rows, case['transactions'], case['host_ns'])
                edges = poll_scope.pin_edges(rows)
                if samples is None:
                    samples = edges
                check(samples == edges, 'Changed handshakes at a world boundary')
    check(profiles['direct']['bins']['model']['calls'] == profiles['lto']['bins']['model']['calls'],
          'Model evaluation count changed')
    interrupts = {}
    for label in ('microscope', 'sleep'):
        work, q, stop, period = ls.workloads(1)[label]
        for name in ('systemc', *PATHS):
            folder = root/name/label
            stats = clock.audit(folder, q, stop, work, period=period, read_only=read_only)
            ls.inspect_windows(folder, stats, period)
            if period == clock.WINDOW:
                ls.check_tape(root/'source.alb', folder/'world.alb', stop//period)
            if name == 'systemc':
                interrupts[label] = stats['interrupts']
            else:
                polling.accelerate.compare_case(root/'systemc'/label, folder)
    return dict(**meta, reference=control, cases=cases, profiles=profiles, interrupts=interrupts,
                interval_sha256=digest(root/'interval-1.dtb'), observations=observations(root))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument('--output', type=Path)
    action.add_argument('--verify', type=Path)
    args = parser.parse_args()
    root = (args.output or args.verify).resolve()
    if args.output:
        capture(root)
    result = inspect(root, bool(args.verify))
    summary = root/'summary.json'
    if args.output:
        summary.write_text(json.dumps(result, indent=2)+'\n')
    else:
        check(json.loads(summary.read_text()) == result, 'Summary does not match raw captures')
    for name in PATHS:
        cases = [v[name] for k, v in result['cases'].items() if k.startswith('pair-')]
        times = [c['host_ns']/1e9 for c in cases]
        print(f'{name} median {median(times):.3f} s ({min(times):.3f}–{max(times):.3f})')


if __name__ == '__main__':
    main()
