"""Pinned single-change experiments on the private direct QEMU diagnostic."""
import argparse
from contextlib import ExitStack
import json
import os
from pathlib import Path
import platform
import re
from statistics import mean, median
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools import polling
from tools.clock_study import check, digest

clock, ls = polling.clock, polling.ls
WORK = ls.workloads(1)
IRQ = ('microscope', 'sleep')
EMU = ROOT/'build/dispatch-qemu/current'
DRIVER = polling.accelerate.DIRECT
BUFFER = clock.BUILD/'board/libclock-direct-buffer.so'
CHANGES = ('cache', 'packet', 'buffer')
ALL_SCHEDULES = (*IRQ, 'poll')


def references(root, cpu, labels=ALL_SCHEDULES):
    root.mkdir(parents=True)
    subprocess.run([ls.WORLD, '--record', root/'source.alb'], check=True)
    subprocess.run([ls.WORLD, '--check', root/'source.alb'], check=True)
    for label in labels:
        (root/label).mkdir()
        for mode in ('continuous', 'stepped'):
            ls.run_case(root, label, mode, WORK[label], shared_cpu=cpu)


def audit_references(root, read_only, labels=ALL_SCHEDULES):
    evidence = {}
    for label in labels:
        work, q, stop, period = WORK[label]
        folder = root/label
        for mode in ('continuous', 'stepped'):
            case = folder/mode
            window = period if mode == 'stepped' else 0
            stats = clock.audit(case, q, stop, work, period=window, read_only=read_only)
            ls.inspect_windows(case, stats, window)
            totals = {k:v for k,v in clock.simulated(stats).items() if k != 'syncs'}
            if not window:
                baseline = totals
            else:
                check(totals == baseline, f'Changed clock totals in {case}')
                ls.equivalent(folder/'continuous', case, period)
                names = clock.observations(case)
                if period == clock.WINDOW:
                    ls.check_tape(root/'source.alb', case/'world.alb', stop//period)
                    names.append('world.alb')
                evidence[label] = {f:digest(case/f) for f in names}
    return evidence


def options(name):
    check(name in ('control', 'profile', *CHANGES), 'Unknown experimental arm')
    return dict(emulator=EMU/('qemu-control' if name == 'buffer' else 'qemu-'+name),
                direct=BUFFER if name == 'buffer' else DRIVER['direct'])


def identities():
    files = [clock.FW, BUFFER, *(EMU/('qemu-'+n) for n in ('control','profile','cache','packet'))]
    hashes = {**polling.inputs(), **{f.name:digest(f) for f in files}}
    expected = json.loads((EMU/'hashes.json').read_text())
    check(all(hashes['qemu-'+k] == v for k,v in expected.items()) and
          hashes['qemu-control'] == hashes['qemu-direct'] and
          hashes['blink.elf'] == clock.FIXTURE['BLINK_SHA'], 'Unexpected build inputs')
    return hashes


def compare(root, label, name, read_only):
    case = root/label/name
    # Compare every raw byte against the fully decoded stepped reference.
    # Derive IRQ rows independently from stderr before comparing irq.txt.
    qlog = (case/'qemu.log').read_text()
    events = ''.join(line+'\n' for line in clock.IRQ_LINES.findall(qlog)).encode()
    if not read_only:
        (case/'irq.txt').write_bytes(events)
    check(events == (case/'irq.txt').read_bytes(), 'IRQ evidence changed')
    polling.accelerate.compare_case(root/label/'stepped', case)
    return clock.counters(case)


IRQ_ARMS = ('control', *CHANGES, 'profile')


def check_irq(root, cpu, arms=IRQ_ARMS):
    for name in arms:
        for label in IRQ:
            ls.run_case(root, label, name, WORK[label], shared_cpu=cpu, **options(name))
            compare(root, label, name, False)


def schedule(loaded):
    # Balance which arm launches first. Rotate the change tested first
    # across rounds so a slow part of the batch doesn't affect just one.
    for i in range(4 if loaded else 6):
        offset = i % len(CHANGES)
        for change in CHANGES[offset:]+CHANGES[:offset]:
            order = ('control', change)
            yield f'{change}-{i+1}', order[::-1] if i % 2 else order
    # Instrumented runs are outside all timing pairs.
    for i in range(2):
        yield f'profile-{i+1}', ('profile',)


def timings(root, cpu, *, plan=schedule, select=options):
    cpus = sorted(os.sched_getaffinity(0))
    hashes = json.loads((root/'inputs.json').read_text())
    check(cpu in cpus and hashes == identities(), 'Missing CPU or changed binaries')
    meta = dict(cpu=cpu, cpus=cpus, kernel=platform.release(), load={},
                source_sha256=digest(root/'source.alb'), dtb_sha256=digest(root/'interval-1.dtb'))
    for mode in ('idle', 'loaded'):
        with ExitStack() as stack:
            workers = ls.busy_workers(stack) if mode == 'loaded' else []
            # Deliberately compete on the selected logical CPU under load.
            targets = [cpu]+[c for c in cpus if c != cpu]
            for w, core in zip(workers, targets):
                os.sched_setaffinity(w.pid, {core})
            for trial, order in plan(bool(workers)):
                key = mode+'-'+trial
                before = ls.cpu_snapshot(workers)
                for name in order:
                    ls.run_case(root, 'poll', key+'-'+name, WORK['poll'],
                                shared_cpu=cpu, **select(name))
                load = ls.load_report(before, ls.cpu_snapshot(workers))
                load['worker_cpus'] = [sorted(os.sched_getaffinity(w.pid)) for w in workers]
                meta['load'][key] = load
                (root/'capture.json').write_text(json.dumps(meta, indent=2)+'\n')
                for name in order:
                    compare(root, 'poll', key+'-'+name, False)
    check(hashes == identities(), 'Binaries changed during capture')


BINS = ('unassigned', 'tcg', 'setup', 'access', 'completion', 'timer', 'sync')


def profile(rows, stats):
    """Exclusive nanoseconds on the one TCG thread, including nested callbacks once."""
    check(len(rows) == 2+len(BINS), 'Missing dispatch measurements')
    total = re.fullmatch(r'DISPATCH total wall=(\d+) cpu=(\d+)', rows[0])
    check(total, 'Malformed dispatch totals')
    result = dict(wall_ns=int(total[1]), cpu_ns=int(total[2]), bins={})
    exits = re.fullmatch(r'DISPATCH tcg_returns=(\d+)', rows[1])
    check(exits, 'Missing TCG return count')
    result['tcg_returns'] = int(exits[1])
    bins = result['bins']
    for name, row in zip(BINS, rows[2:], strict=True):
        m = re.fullmatch(rf'DISPATCH {name} calls=(\d+) wall=(\d+) cpu=(\d+)', row)
        check(m, f'Malformed {name} timings')
        bins[name] = dict(calls=int(m[1]), wall_ns=int(m[2]), cpu_ns=int(m[3]))
    for key in ('wall_ns', 'cpu_ns'):
        check(0 < result[key] == sum(b[key] for b in bins.values()), f'Unbalanced {key}')
    check(all(bins[n]['calls'] == stats['transactions'] for n in ('setup','access','completion')),
          'Incomplete GP0 scopes')
    check(bins['tcg']['calls'] > 0 and bins['unassigned']['calls'] == 0 and
          bins['sync']['calls'] == stats['syncs'] and
          stats['syncs'] - bins['timer']['calls'] in (0, 1), 'Incomplete CPU or sync scopes')
    check(0 <= bins['tcg']['calls'] - result['tcg_returns'] <= 1, 'Invalid TCG return count')
    return result


def inspect_case(root, label, name, arm, cpu):
    case = root/label/name
    stats = compare(root, label, name, True)
    usage = json.loads((case/'host.json').read_text())
    masks = usage['masks']
    check(usage['user_us'] > 0 and usage['system_us'] >= 0, 'Invalid CPU use')
    check(len(masks) >= 2 and all(m == [cpu] for m in masks), 'Invalid thread placement')
    timing = json.loads((case/'elapsed.json').read_text())
    marks, elapsed = timing['releases_ns'], timing['total_ns']
    check(elapsed >= stats['wall_ns'] > 0 and len(marks) == (0 if label == 'microscope' else 4)
          and all(a < b for a,b in zip([0]+marks, marks+[elapsed])), 'Invalid host intervals')
    result = dict(host_ns=elapsed, threads=len(masks), user_us=usage['user_us'],
                  system_us=usage['system_us'])
    if marks:
        result.update(releases_ns=marks, p99_ns=max(b-a for a,b in zip(marks,marks[1:])))
    rows = [s for s in (case/'qemu.log').read_text().splitlines() if s.startswith('DISPATCH ')]
    check(not any(s.startswith(('COST ', 'PROFILE ')) for s in (case/'worker.log').read_text().splitlines()),
          'Instrumented driver in timing study')
    if arm == 'profile':
        result['profile'] = profile(rows, stats)
        check(result['profile']['wall_ns'] <= elapsed, 'Profile exceeds host time')
    else:
        check(not rows, 'Dispatch instrumentation in timing pair')
    return result


def check_load(load, cpu, cpus, loaded):
    count = max(1,len(cpus)//2) if loaded else 0
    targets = [cpu]+[c for c in cpus if c != cpu]
    check(load['load_workers'] == len(load['worker_cpu_seconds']) == count
          and all(t > 0 for t in load['worker_cpu_seconds'])
          and load['worker_cpus'] == [[c] for c in targets[:count]], 'Missing or misplaced load')


def inspect(root, obs, *, plan=schedule, arms=IRQ_ARMS):
    meta = json.loads((root/'capture.json').read_text())
    hashes = json.loads((root/'inputs.json').read_text())
    cpu = meta['cpu']
    check(cpu in meta['cpus'] and meta['source_sha256'] == digest(root/'source.alb')
          and meta['dtb_sha256'] == digest(root/'interval-1.dtb'), 'Changed benchmark input')
    check(hashes['qemu-direct'] == hashes['qemu-control'] and
          hashes['blink.elf'] == clock.FIXTURE['BLINK_SHA'], 'Unknown control')
    irq = {label:{arm:inspect_case(root,label,arm,arm,cpu)
                  for arm in arms} for label in IRQ}
    cases = {}
    for mode in ('idle','loaded'):
        for trial, order in plan(mode == 'loaded'):
            key = mode+'-'+trial
            check_load(meta['load'][key], cpu, meta['cpus'], mode == 'loaded')
            cases[key] = {arm:inspect_case(root, 'poll', key+'-'+arm, arm, cpu) for arm in order}
    check(list(cases) == list(meta['load']), 'Incomplete trial schedule')
    return dict(**meta, sha256=hashes, observations=obs, irq=irq, cases=cases)


def process_cpu(case):
    return case['user_us'] + case['system_us']


def report(summary):
    for mode in ('idle','loaded'):
        print(f'{mode}  |  paired elapsed and QEMU process CPU changes')
        for arm in CHANGES:
            pairs = [p for k,p in summary['cases'].items() if k.startswith(mode+'-'+arm+'-')]
            ratios = [p[arm]['host_ns']/p['control']['host_ns'] for p in pairs]
            cpu = [process_cpu(p[arm])/process_cpu(p['control']) for p in pairs]
            print(f'  {arm:10}  wall {100*(median(ratios)-1):+7.2f}%'
                  f'  CPU {100*(median(cpu)-1):+7.2f}%  faster {sum(r < 1 for r in ratios)}/{len(pairs)}')
        profiles = [p['profile']['profile'] for k,p in summary['cases'].items()
                    if k.startswith(mode+'-profile-')]
        print(f'  Separate profiles ({len(profiles)})  |  mean wall and thread CPU ms')
        for name in (*BINS,'total'):
            rows = profiles if name == 'total' else [p['bins'][name] for p in profiles]
            print(f"  {name:10}  {mean(r['wall_ns'] for r in rows)/1e6:10.4f}"
                  f"  {mean(r['cpu_ns'] for r in rows)/1e6:10.4f}")


def check_irq_inputs(obs, hashes, source, dtb):
    ref = json.loads((ROOT/'docs/evidence/dispatch.json').read_text())
    check(obs == {k:ref['observations'][k] for k in IRQ}, 'IRQ reference changed')
    check(source == ref['source_sha256'] and dtb == ref['dtb_sha256'],
          'Changed source or microscope DTB')
    check(hashes['firmware.elf'] == ref['sha256']['firmware.elf'] and
          hashes['qemu-direct'] == hashes['qemu-control'], 'Unknown IRQ control')


def irq_check(root, capture, cpu):
    manifest = root/'irq-summary.json'
    if capture:
        hashes = identities()
        references(root, cpu, IRQ)
        (root/'inputs.json').write_text(json.dumps(hashes, indent=2)+'\n')
    else:
        saved = json.loads(manifest.read_text())
        hashes = json.loads((root/'inputs.json').read_text())
        cpu = saved['cpu']
    obs = audit_references(root, not capture, IRQ)
    check_irq_inputs(obs, hashes, digest(root/'source.alb'), digest(root/'interval-1.dtb'))
    if capture:
        check_irq(root,cpu)
        check(hashes==identities(), 'Binaries changed during capture')
    cases = {label:{arm:inspect_case(root,label,arm,arm,cpu) for arm in IRQ_ARMS}
             for label in IRQ}
    result = dict(cpu=cpu,sha256=hashes,observations=obs,irq=cases)
    if capture:
        manifest.write_text(json.dumps(result,indent=2)+'\n')
    else:
        check(result==saved,'Changed IRQ summary')
    print('IRQ checks passed for microscope and sleep. Four SystemC boots and ten direct boots.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument('--output', type=Path)
    action.add_argument('--verify', type=Path)
    action.add_argument('--report', type=Path, help='Display a summary JSON without raw logs')
    parser.add_argument('--cpu', type=int)
    parser.add_argument('--irq-only',action='store_true',
                        help='Capture or verify both IRQ schedules without polling or load workers')
    args = parser.parse_args()
    if args.irq_only and args.report:
        parser.error('--irq-only requires --output or --verify')
    if args.report:
        report(json.loads(args.report.read_text()))
        return
    root = (args.output or args.verify).resolve()
    if args.verify and (root/'irq-summary.json').is_file() != args.irq_only:
        parser.error('Verification mode differs from the capture. Check --irq-only.')
    cpu = args.cpu
    if args.output and cpu is None:
        cpu = min(os.sched_getaffinity(0))
    if args.irq_only:
        irq_check(root,bool(args.output),cpu)
        return
    if args.output:
        hashes = identities()
        references(root, cpu)
        (root/'inputs.json').write_text(json.dumps(hashes, indent=2)+'\n')
    obs = audit_references(root, bool(args.verify))
    previous = json.loads((ROOT/'docs/evidence/rtl-study.json').read_text())
    check(obs == previous['observations'], 'SystemC diverged from Round 9')
    if args.output:
        check_irq(root, cpu)
        timings(root, cpu)
    result = inspect(root, obs)
    summary = root/'summary.json'
    if args.output:
        summary.write_text(json.dumps(result, indent=2)+'\n')
    else:
        check(result == json.loads(summary.read_text()), 'Changed dispatch summary')
    report(result)


if __name__ == '__main__':
    main()
