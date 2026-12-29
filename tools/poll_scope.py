#!/usr/bin/env python3
"""Attribute polling time and join measured AXI edges to the four recorded world frames."""
import argparse
import json
from pathlib import Path
import re
import shutil
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools import polling as study
from tools.clock_study import WINDOW, check, digest

clock, ls = study.clock, study.ls
ENTRY = clock.BUILD/'board/clock-entry-profile'
DIRECT = clock.BUILD/'board/libclock-direct-profile.so'
BINS = 'dispatch service align fence settle model trace send receive poll world'.split()
TIMES = range(WINDOW, study.POLL[2]+1, WINDOW)


def capture(root, reference, meta):
    hashes = study.inputs()
    check(all(hashes[k] == v for k,v in meta['sha256'].items()
              if k not in ('clock-entry', 'libclock-direct.so')), 'Changed benchmark input')
    root.mkdir(parents=True)
    shutil.copyfile(reference/'source.alb', root/'source.alb')
    identities = {p.name:digest(p) for p in (ENTRY, DIRECT)}
    (root/'drivers.json').write_text(json.dumps(identities, indent=2)+'\n')
    options = dict(systemc=dict(entry=ENTRY), shared=dict(entry=ENTRY, shared_cpu=meta['shared_cpu']),
                   direct=dict(emulator=study.accelerate.DIRECT['emulator'], direct=DIRECT))
    for name in study.PATHS:
        (root/name).mkdir()
        ls.run_case(root, name, 'stepped', study.POLL, **options[name])


def breakdown(rows, n, host_ns):
    raw = [s for s in rows if s.startswith('COST ')]
    check(len(raw) == len(BINS)+1, 'Missing timing categories')
    total = int(raw[0].removeprefix('COST total_ns='))
    bins = {}
    for key, row in zip(BINS, raw[1:], strict=True):
        m = re.fullmatch(rf'COST {key} calls=(\d+) ns=(\d+)', row)
        check(m, f'Malformed {key} profile')
        bins[key] = dict(calls=int(m[1]), ns=int(m[2]))
    check(0 < total == sum(item['ns'] for item in bins.values()) <= host_ns, 'Timing sum mismatch')
    check(bins['service']['calls'] == n and bins['world']['calls'] == len(TIMES)
          and bins['model']['calls'] > n and bins['trace']['calls'] >= n, 'Incomplete timing coverage')
    return dict(total_ns=total, bins=bins)


def pin_edges(rows):
    edges = {}
    expected = [t+offset for t in TIMES for offset in range(-30,31,10) if t+offset <= TIMES[-1]]
    for s in rows:
        if s.startswith('EDGE '):
            _, ns, pins = s.split(' ', 2)
            t = int(ns.removeprefix('ns='))
            check(t not in edges, 'Repeated edge')
            edges[t] = ls.pins_at(pins)
    check(list(edges) == expected, 'Missing or out-of-order rising edges')
    return edges


def frames(path):
    header, *body, end = path.read_text().splitlines()
    check(header.startswith('ALBATROSS-1 ') and header.split()[2] == '200' and
          end == f'END {len(TIMES)}' and len(body) == len(TIMES), 'Unexpected recording format')
    result = []
    for i, line in enumerate(body, 1):
        f = line.split()
        check(int(f[0]) == i and len(f) == 31, 'Unexpected demo row')
        def value(j):
            return struct.unpack('>d', int(f[j],16).to_bytes(8,'big'))[0]
        # ALBATROSS-1, default piston tape. See world/recording.cpp::encode.
        result.append(dict(tick=i, latitude=value(10), longitude=value(11),
                           agl=value(13), airspeed=value(17), throttle=value(9)))
    return result


def windows(folder, edges):
    holds, acks, _ = ls.messages(folder)
    frames_at = frames(folder/'world.alb')
    events = []
    for t, hold, ack, frame in zip(TIMES, holds, acks, frames_at, strict=True):
        _, _, ns, phase, issued, done, wait, pins = hold.split(' ',7)
        check(int(ns) == t and edges[t] == ls.pins_at(pins), f'Edge and hold differ at {t}')
        events.append(dict(ns=t, phase=phase, frame=frame, issued=int(issued.split('=')[1]),
                           done=int(done.split('=')[1]), wait=int(wait.split('=')[1]),
                           insns=int(ack.split('insns=')[1].split()[0]),
                           edges=[[at,*p] for at,p in edges.items() if abs(t-at)<=30]))
    wanted = {e['issued']:e for e in events}
    bus = (row for row in clock.bus_rows(folder) if row.startswith('BUS '))
    for number, (row, span) in enumerate(zip(bus, clock.transfer_lines(folder), strict=True), 1):
        if number not in wanted:
            continue
        event = wanted[number]
        fields = clock.bus_fields(row)
        _, start, end = span.split()
        start, end = int(start), int(end)//1000
        # The polling boot has one write followed by reads. Establish each
        # selected read's accept and response from cumulative pin counts.
        check(fields['op'] == 'R' and int(fields['n']) == number, 'Expected polling read')
        for at, ar, r, aw, w, b in event['edges']:
            check(aw == w == b == 1 and 0 <= ar-r <= 1, 'Invalid polling handshake')
        def crossing(index):
            points = event['edges']
            hits = [b[0] for a,b in zip(points,points[1:])
                    if a[index] == number-2 and b[index] == number-1]
            check(len(hits) == 1, 'Missing or repeated handshake')
            return hits[0]
        accepted = crossing(1)
        check(start <= accepted < end == crossing(2), 'Pin evidence disagrees with transfer span')
        event.update(start=start, accepted=accepted, end=end, address=fields['addr'], data=fields['data'])
    check(all('end' in e for e in events), 'Missing read')
    return events


def inspect(root, reference, meta, read_only):
    ref = reference/'systemc/trial-1'
    check(digest(root/'source.alb') == meta['source_sha256'], 'Changed pilot input')
    profiles = {}
    baseline = None
    for name in study.PATHS:
        folder = root/name/'stepped'
        case = study.inspect_case(folder, ref, read_only)
        rows = (folder/'worker.log').read_text().splitlines()
        costs = breakdown(rows, case['transactions'], case['host_ns'])
        edges = pin_edges(rows)
        if baseline is None:
            baseline = edges
        check(baseline == edges, f'Changed pin samples in {name}')
        profiles[name] = dict(**case, **costs)
    return dict(reference_sha256=digest(reference/'summary.json'),
                drivers=json.loads((root/'drivers.json').read_text()), profiles=profiles,
                windows=windows(root/'systemc/stepped',baseline))


def report(result, meta):
    data = dict(windows=result['windows'], profiles=result['profiles'], cases=meta['cases'],
                workers=meta['load']['loaded']['load_workers'], cpu=meta['shared_cpu'])
    return Path(__file__).with_suffix('.html').read_text().replace(
        '/*DATA*/',json.dumps(data, separators=(',',':'), allow_nan=False).replace('<',r'\u003c'))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference', type=Path, required=True, help='Completed polling.py capture')
    parser.add_argument('--report', type=Path)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument('--output', type=Path)
    action.add_argument('--verify', type=Path)
    args = parser.parse_args()
    root = (args.output or args.verify).resolve()
    reference = args.reference.resolve()
    meta = json.loads((reference/'summary.json').read_text())
    ref = reference/'systemc/trial-1'
    for f,h in {**meta['observations'], **meta['cases']['trial-1']['systemc']['logs']}.items():
        check(digest(ref/f) == h, f'Changed SystemC reference {f}')
    if args.output:
        capture(root, reference, meta)
    result = inspect(root, reference, meta, bool(args.verify))
    summary = root/'summary.json'
    if args.output:
        summary.write_text(json.dumps(result, indent=2)+'\n')
    else:
        check(json.loads(summary.read_text()) == result, 'Changed scope evidence')
    if args.report:
        with args.report.open('x') as out:
            out.write(report(result,meta))
    print('All three profiles matched the polling reference and all sampled edges agreed.')


if __name__ == '__main__':
    main()
