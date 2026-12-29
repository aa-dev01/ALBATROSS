#!/usr/bin/env python3
"""Locate the first changed observation per stream in two saved clock captures."""
import argparse
from itertools import zip_longest
import json
from pathlib import Path
import re
import sys

if __package__:
    from . import clock_study as clock
else:
    import clock_study as clock


ARCHIVE = clock.ROOT / 'docs/evidence/clock'
PROBES = ('ALB SYNC ', 'ALB ACK ', 'ALB WARP ', 'ALB COMMIT ')


def lines(paths):
    for path in paths:
        with path.open(encoding='utf-8', newline='') as stream:
            yield from stream


def qemu(folder, probes=True):
    for row in lines([folder / 'qemu.log']):
        # Process names, socket paths and startup diagnostics are host details.
        if row.startswith(PROBES) and not probes:
            continue
        if row.startswith('ALB ') or clock.IRQ_LINES.match(row):
            yield row


def shutdown(folder):
    # Both rp_exit paths sample the same normalized clock. The direct driver
    # has no socket to disconnect. Stock shutdown follows host detection of PASS.
    for row in lines([folder / 'qemu.log']):
        match = re.search(r'(?:Disconnected|Completed direct diagnostic) (clk=.*)', row)
        if match:
            yield row[match.start(1):]


def worker(folder):
    for row in lines([folder / 'worker.log']):
        if row.startswith('STOP '):
            # The direct driver calls the same terminal PL clock rtl_ps.
            row = row.replace(' systemc_ps=', ' rtl_ps=')
            yield re.sub(r' wall_ns=\d+(?=\s|$)', '', row)
        elif row.startswith(('PINS ', 'WINDOW ')):
            yield row


def first_change(name, left, right):
    """Retain order, including ties. Only anchor to a completed common exchange."""
    prefix = 0
    last = pending = sync = None
    for a, b in zip_longest(left, right):
        if a != b:
            return dict(status='changed', prefix=prefix, last=last, left=a, right=b, sync=sync)
        prefix += 1
        last = a
        if name == 'bus.log.clock' and a.startswith('SYNC '):
            sync = a
        if name != 'qemu.log':
            continue
        if a.startswith('ALB SYNC '):
            pending = a
        elif a.startswith('ALB ACK '):
            if pending and a.split()[2:4] == pending.split()[2:4]:
                sync = a
            pending = None
    return dict(status='match' if prefix else 'empty', prefix=prefix)


def before_bus(folders, change):
    """Only compare PL times with PL times, strictly before either changed row."""
    times = [clock.bus_fields(row).get('ps', '') for row in (change['left'], change['right']) if row]
    if not all(t.isdecimal() for t in times):
        return None
    boundary = min(map(int, times))
    sync = None
    for a, b in zip(*(lines([p / 'bus.log.clock']) for p in folders)):
        if a != b or int(a.split()[2]) >= boundary:
            break
        if a.startswith('SYNC '):
            sync = a
    return sync


def compare(left, right):
    folders = left, right
    for p in folders:
        if not p.is_dir():
            raise ValueError(f'No capture directory at {p}')
    streams = {}

    def add(name, filename, read):
        missing = [side for side, p in zip(('left', 'right'), folders) if not (p / filename).is_file()]
        if missing:
            streams[name] = dict(status='missing', missing=missing)
        else:
            streams[name] = first_change(name, read(left), read(right))

    # A clean emulator omits the optional probes. Never mistake the first extra
    # probe for a changed interrupt, or infer the missing order from irq.txt.
    probes = [(p / 'qemu.log').is_file() and any(row.startswith(PROBES) for row in qemu(p))
              for p in folders]
    add('qemu.log', 'qemu.log', lambda p: qemu(p, all(probes)))
    add('IRQ receipts', 'qemu.log', lambda p: (r for r in qemu(p) if r.startswith('VZLAB_IRQ_RECEIPT ')))
    add('IRQ entries', 'qemu.log', lambda p: (r for r in qemu(p) if r.startswith('VZLAB_IRQ_ENTRY ')))
    add('bus.log', 'bus.log', lambda p: lines(clock.bus_segments(p)))
    add('uart.log', 'uart.log', lambda p: lines([p / 'uart.log']))
    add('bus.log.clock', 'bus.log.clock', lambda p: lines([p / 'bus.log.clock']))
    add('GP0 transfers', 'bus.log.clock', lambda p: (r.decode() for r in clock.transfer_lines(p)))
    add('irq.txt', 'irq.txt', lambda p: lines([p / 'irq.txt']))
    add('worker.log', 'worker.log', worker)
    add('world.alb', 'world.alb', lambda p: lines([p / 'world.alb']))
    add('Shutdown clock', 'qemu.log', shutdown)

    bus = streams['bus.log']
    if bus['status'] == 'changed' and streams['bus.log.clock']['status'] != 'missing':
        bus['sync'] = before_bus(folders, bus)
    statuses = {s['status'] for s in streams.values()}
    incomplete = probes[0] != probes[1] or any(len(s.get('missing', [])) == 1 for s in streams.values())
    if 'changed' in statuses:
        result = 'different'
    elif incomplete or 'match' not in statuses:
        result = 'inconclusive'
    else:
        result = 'recorded streams match'
    return dict(left=str(left), right=str(right), result=result, probes=probes, streams=streams)


def describe(row):
    if row is None:
        return '<end of stream>'
    if row.startswith('BUS '):
        fields = clock.bus_fields(row)
        if not {'op', 'n', 'addr', 'data', 'ps', 'size', 'status'} <= fields.keys():
            return row.rstrip('\r\n')
        op = {'R': 'read', 'W': 'write'}.get(fields['op'], fields['op'])
        return (f"{op} #{fields['n']}  addr=0x{fields['addr']} data=0x{fields['data']}  "
                f"ps={fields['ps']} size={fields['size']} status={fields['status']}")
    return row.rstrip('\r\n')


def counter_delta(change):
    a, b = (clock.bus_fields(change[side] or '') for side in ('left', 'right'))
    counter = dict(op='R', addr='43c00024', status='1', size='4')
    if not a.get('n') or a['n'] != b.get('n'):
        return
    if not all(counter.items() <= row.items() for row in (a, b)):
        return
    try:
        ticks = int(b['data'], 16) - int(a['data'], 16)
        ps = int(b['ps']) - int(a['ps'])
    except (KeyError, ValueError):
        return  # A damaged observation can still be displayed verbatim.
    print(f'  Right minus left  {ticks:+d} counter ticks, {ps:+d} ps at completion')


def render(report):
    print(f"Left   {report['left']}\nRight  {report['right']}")
    print('Order is local to each stream. Host paths and wall_ns are excluded.')
    if not all(report['probes']):
        absent = ', '.join(side for side, has in zip(('left', 'right'), report['probes']) if not has)
        print(f'QEMU sync/idle probes unavailable on {absent}. Comparing shared event types only.')
    for name, diff in report['streams'].items():
        status = diff['status']
        if status == 'missing':
            print(f"{name}  unavailable on {', '.join(diff['missing'])}")
        elif status == 'empty':
            print(f'{name}  no events recorded')
        elif status == 'match':
            print(f"{name}  {diff['prefix']} events match")
        else:
            print(f"{name}  first change #{diff['prefix'] + 1} after {diff['prefix']} common events")
            if diff['sync']:
                print(f"  Last common sync  {describe(diff['sync'])}")
            elif name in ('qemu.log', 'bus.log', 'bus.log.clock'):
                print('  No preceding common sync established in this stream')
            if diff['last'] and diff['last'] != diff['sync']:
                print(f"  Last common  {describe(diff['last'])}")
            a, b = describe(diff['left']), describe(diff['right'])
            if a == b:  # Preserve otherwise invisible byte differences, including a lost newline.
                a, b = repr(diff['left']), repr(diff['right'])
            print(f"  Left         {a}\n  Right        {b}")
            if name == 'bus.log':
                counter_delta(diff)
    print(report['result'])


def main():
    parser = argparse.ArgumentParser(description=__doc__, epilog=(
        'Without paths, compare archived early-irq and late-irq. '
        'Exit 0 for matching recorded streams, 1 for a difference, 2 for inconclusive input or errors.'))
    parser.add_argument('captures', nargs='*', type=Path, metavar='DIR')
    parser.add_argument('--json', action='store_true', help='emit the compared records and prefix counts as JSON')
    args = parser.parse_args()
    if len(args.captures) not in (0, 2):
        parser.error('provide both capture directories or neither')
    try:
        report = compare(*(args.captures or [ARCHIVE / 'early-irq', ARCHIVE / 'late-irq']))
    except (OSError, ValueError, IndexError, KeyError) as exc:
        parser.error(f'cannot compare captures: {exc}')
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        render(report)
    return {'recorded streams match': 0, 'different': 1, 'inconclusive': 2}[report['result']]


if __name__ == '__main__':
    sys.exit(main())
