#!/usr/bin/env python3
"""Measure a private direct RTL driver against a retained SystemC lockstep run."""
import argparse
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools import lockstep as ls
from tools.clock_study import WINDOW, check, digest

clock = ls.clock
DIRECT = dict(emulator=ROOT/'build/direct-qemu/current/qemu-direct',
              direct=clock.BUILD/'board/libclock-direct.so')


def controls(count):
    cases = ls.workloads(count)
    # Only the spin fixture leaves reset asserted and has no GP0 or IRQ activity.
    return {
        'profile-systemc': ('poll', 'continuous', cases['poll'], dict(profile=True)),
        'profile-direct': ('poll', 'continuous', cases['poll'], dict(**DIRECT, profile=True)),
        'all-edges': ('compute', 'stepped', cases['compute'], dict(**DIRECT, all_edges=True)),
        'world-timer': ('compute', 'stepped', ('spin', WINDOW, count*WINDOW, WINDOW), DIRECT),
    }


def capture(root, reference, count):
    ls.capture(root, count, reference/'source.alb', **DIRECT)
    for name, (_, mode, workload, options) in controls(count).items():
        (root/name).mkdir()
        clock.hardware(root, workload[1])
        ls.run_case(root, name, mode, workload, **options)
    files = [clock.ENTRY, ls.EMU, root/f'interval-{WINDOW}.dtb']
    (root/'controls.json').write_text(json.dumps({f.name: digest(f) for f in files}, indent=2)+'\n')


def compare_case(ref, candidate, *, timer_control=False):
    check(ls.messages(ref) == ls.messages(candidate), f'Changed window or pin evidence in {candidate}')
    a, b = [clock.simulated(clock.counters(p)) for p in (ref, candidate)]
    check('systemc_ps' in a, 'Expected a SystemC reference')
    a['rtl_ps'] = a.pop('systemc_ps')
    if 'systemc_ps' in b:
        b['rtl_ps'] = b.pop('systemc_ps')
    if timer_control:
        # A *different* synchronization schedule, audited separately. No bus
        # operation or interrupt is allowed to hide behind this exception.
        check(a['transactions'] == b['transactions'] == 0 and
              a.pop('syncs') == a['peer_ns']//1000 and b.pop('syncs') == b['peer_ns']//WINDOW,
              'Unexpected reset-only timer control')
        for name in ('bus.log', 'irq.txt', 'uart.log'):
            check((ref/name).read_bytes() == (candidate/name).read_bytes(), f'Changed {name}')
    else:
        clock.compare(ref, candidate)
    check(a == b, f'Changed clock totals in {candidate}')
    if (ref/'world.alb').exists():
        check((ref/'world.alb').read_bytes() == (candidate/'world.alb').read_bytes(),
              f'World changed in {candidate}')


def inspect_control(root, reference, name, config, read_only):
    label, mode, (work, q, stop, period), options = config
    folder = root/name/mode
    period = 0 if mode == 'continuous' else period
    stats = clock.audit(folder, q, stop, work, period=period, read_only=read_only)
    ls.inspect_windows(folder, stats, period)
    compare_case(reference/label/mode, folder, timer_control=name == 'world-timer')
    elapsed = json.loads((folder/'elapsed.json').read_text())['total_ns']
    check(elapsed >= stats['wall_ns'], 'Control elapsed time mismatch')
    files = clock.observations(folder) + ['qemu.log', 'worker.log', 'elapsed.json']
    result = dict(quantum_ns=q, elapsed_ns=elapsed, **stats)
    if period:
        files.append('world.alb')
    if options.get('profile'):
        rows = re.findall(r'^PROFILE transfers=(\d+) service_ns=(\d+) gap_ns=(\d+)$',
                          (folder/'worker.log').read_text(), re.M)
        check(len(rows) == 1, 'Expected one GP0 timing record')
        n, service, gaps = map(int, rows[0])
        check(n == stats['transactions'] > 1 and min(service, gaps) > 0 and
              service + gaps <= stats['wall_ns'], 'Invalid GP0 timing')
        result.update(service_ns=service, gap_ns=gaps, mean_service_ns=service/n, mean_gap_ns=gaps/(n-1))
    result['sha256'] = {name: digest(folder/name) for name in files}
    return result


def inspect(root, reference, ref, read_only):
    current = ls.inspect(root, read_only)
    check(current['steps'] == ref['steps'], 'Changed compute length')
    for key in ('albatross', 'spin.elf', 'firmware.elf', 'blink.elf', 'vzlab_arm_native.so',
                'source.alb', 'hardware.dtb', 'interval-1.dtb', 'windows.patch'):
        check(current['sha256'][key] == ref['sha256'][key], f'Changed reference input {key}')
    ratios = {}
    for label, study in current['workloads'].items():
        check('rtl_ps' in study['stats'], 'Missing direct RTL measurement')
        ratios[label] = {}
        for mode, case in study['cases'].items():
            compare_case(reference/label/mode, root/label/mode)
            prior = ref['workloads'][label]['cases'][mode]
            ratios[label][mode] = dict(reference_ns=prior['host_elapsed_ns'], direct_ns=case['host_elapsed_ns'],
                                       speedup=prior['host_elapsed_ns']/case['host_elapsed_ns'])
    hashes = json.loads((root/'controls.json').read_text())
    dtb = f'interval-{WINDOW}.dtb'
    check(hashes[dtb] == digest(root/dtb), 'Changed timer hardware')
    profiles = {name: inspect_control(root, reference, name, config, read_only)
                for name, config in controls(ref['steps']).items()}
    return dict(reference_sha256=digest(reference/'summary.json'), comparisons=ratios,
                control_inputs=hashes, controls=profiles, direct=current)


def report(root, reference, result):
    intervals = {}
    for mode in ('stepped', 'loaded'):
        values = []
        for path in (reference, root):
            marks = json.loads((path/'compute'/mode/'elapsed.json').read_text())['releases_ns']
            values.append([b-a for a, b in zip(marks, marks[1:])])
        intervals[mode] = values
    data = dict(ratios=result['comparisons'], intervals=intervals,
                steps=result['direct']['steps'], workers=result['direct']['load']['loaded']['load_workers'])
    template = (ROOT/'tools/accelerate.html').read_text()
    return template.replace('/*DATA*/', json.dumps(data, separators=(',', ':')))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference', type=Path, required=True, help='Existing lockstep run directory')
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument('--output', type=Path, help='Fresh direct run directory')
    action.add_argument('--verify', type=Path, help='Recheck both captures offline')
    parser.add_argument('--report', type=Path, help='Write a standalone comparison after verification')
    args = parser.parse_args()
    root = (args.output or args.verify).resolve()
    reference = args.reference.resolve()
    if args.output and root.exists():
        parser.error('Output directory already exists')
    print('Auditing the SystemC reference', flush=True)
    ref = ls.inspect(reference, True)
    check(ref == json.loads((reference/'summary.json').read_text()), 'Changed reference summary')
    if args.output:
        capture(root, reference, ref['steps'])
    result = inspect(root, reference, ref, bool(args.verify))
    summary = root/'summary.json'
    if args.output:
        summary.write_text(json.dumps(result, indent=2)+'\n')
    else:
        check(result == json.loads(summary.read_text()), 'Changed direct summary')
    if args.report:
        with args.report.open('x') as out:
            out.write(report(root, reference, result))
    for label, modes in result['comparisons'].items():
        print(f"{label:12} stepped {modes['stepped']['speedup']:.2f}x  loaded {modes['loaded']['speedup']:.2f}x")
    print('All 12 direct cases matched. Four diagnostic controls verified.')


if __name__ == '__main__':
    main()
