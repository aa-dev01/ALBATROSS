#!/usr/bin/env python3
"""Compare host scheduling on the same 20 ms stepped polling boot."""
import argparse
from contextlib import ExitStack
import json
from math import ceil
import os
from pathlib import Path
import platform
from statistics import median
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools import accelerate, lockstep as ls
from tools.clock_study import check, digest

clock = ls.clock
POLL = ls.workloads(1)['poll']
PATHS = ('systemc', 'shared', 'direct')


def schedule():
    # Each path runs first, second and third once without synthetic load.
    for i in range(3):
        yield f'trial-{i+1}', PATHS[i:] + PATHS[:i]
    yield 'loaded', PATHS[::-1]


def inputs():
    files = [ls.WORLD, ls.EMU, clock.ENTRY, clock.RTL, clock.DTB, clock.BUILD/'board/blink.elf',
             *accelerate.DIRECT.values()]
    return {f.name: digest(f) for f in files}


def capture(root):
    root.mkdir(parents=True)
    identity = inputs()
    check(identity['blink.elf'] == clock.FIXTURE['BLINK_SHA'], 'Unknown polling ELF')
    cpus = sorted(os.sched_getaffinity(0))
    check(len(cpus) > 1, 'Need at least two available CPUs to compare affinity')
    meta = dict(sha256=identity, cpus=cpus, shared_cpu=cpus[0], host=platform.release(), load={})
    subprocess.run([ls.WORLD, '--record', root/'source.alb'], check=True)
    subprocess.run([ls.WORLD, '--check', root/'source.alb'], check=True)
    meta['source_sha256'] = digest(root/'source.alb')
    options = dict(systemc={}, shared=dict(shared_cpu=cpus[0]), direct=accelerate.DIRECT)
    for name in PATHS:
        (root/name).mkdir()
    for trial, order in schedule():
        with ExitStack() as stack:
            workers = ls.busy_workers(stack) if trial == 'loaded' else []
            before = ls.cpu_snapshot(workers)
            for name in order:
                ls.run_case(root, name, trial, POLL, **options[name])
            meta['load'][trial] = ls.load_report(before, ls.cpu_snapshot(workers))
        (root/'capture.json').write_text(json.dumps(meta, indent=2)+'\n')
    check(inputs() == identity, 'Board inputs changed during capture')


def inspect_case(folder, reference, read_only):
    work, q, stop, period = POLL
    stats = clock.audit(folder, q, stop, work, period=period, read_only=read_only)
    ls.inspect_windows(folder, stats, period)
    ls.check_tape(folder.parents[1]/'source.alb', folder/'world.alb', stop//period)
    if folder != reference:
        accelerate.compare_case(reference, folder)
    timing = json.loads((folder/'elapsed.json').read_text())
    marks, total = timing['releases_ns'], timing['total_ns']
    check(len(marks) == stop//period and total >= stats['wall_ns'] > 0 and
          all(a < b for a,b in zip([0]+marks, marks+[total])), 'Invalid host intervals')
    gaps = sorted(b-a for a,b in zip(marks, marks[1:]))
    return dict(host_ns=total, releases_ns=marks, p99_ns=gaps[ceil(.99*len(gaps))-1],
                insns=stats['insns'], speed=stop/total, insns_per_s=stats['insns']*1e9/total,
                transactions=stats['transactions'], wait_ns=stats['wait_ns'],
                logs={f:digest(folder/f) for f in ('worker.log','qemu.log','elapsed.json')})


def inspect(root, read_only):
    meta = json.loads((root/'capture.json').read_text())
    check(meta['sha256']['blink.elf'] == clock.FIXTURE['BLINK_SHA'] and
          meta['source_sha256'] == digest(root/'source.alb'), 'Changed benchmark input')
    reference = root/'systemc/trial-1'
    cases = {}
    for trial, order in schedule():
        busy = meta['load'][trial]
        count = max(1,len(meta['cpus'])//2) if trial == 'loaded' else 0
        check(busy['load_workers'] == len(busy['worker_cpu_seconds']) == count and
              all(n > 0 for n in busy['worker_cpu_seconds']), 'Missing or unexpected CPU load')
        cases[trial] = {}
        for name in order:
            print('Checking', trial, name, flush=True)
            cases[trial][name] = inspect_case(root/name/trial, reference, read_only)
    hashes = {f:digest(reference/f) for f in clock.observations(reference)+['world.alb']}
    return dict(**meta, cases=cases, observations=hashes)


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
        check(json.loads(summary.read_text()) == result, 'Changed polling summary')
    for name in PATHS:
        times = [c[name]['host_ns']/1e9 for k,c in result['cases'].items() if k != 'loaded']
        print(f'{name} median {median(times):.3f} s, range {min(times):.3f}–{max(times):.3f} s')


if __name__ == '__main__':
    main()
