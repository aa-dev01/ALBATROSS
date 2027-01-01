"""Measure synchronization intervals against a cold 1 ns IRQ boot on both paths."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools import accelerate
from tools.clock_study import check, digest

clock = accelerate.clock
SYSTEMC = clock.QEMU/'qemu-clock'
DIRECT = accelerate.DIRECT
ARCHIVE = ROOT/'docs/evidence/clock'
HORIZON = clock.IRQ_STOP


def intervals(gap):
    """Include the original lab interval once, even if it is also a neighbor."""
    return sorted({1000, *range(gap,gap+23)} | {q+delta for q in range(1,gap+1) if gap%q == 0 for delta in (0,1)})


def predict(q, gap, pc):
    # The stock compute loop consists of 11 ARM instructions, with the
    # final branch returning to 0x1002f0. It has no GP0 accesses.
    lag = (-gap) % q
    first = 0x1002f0
    slot = (int(pc,16)-first)//4
    return lag, format(first + 4*((slot+lag)%11), 'x')


def validate(row, gap, baseline):
    irq, q = row['first'], row['interval_ns']
    lag, pc = predict(q,gap,baseline['pc'])
    check(irq['edge_ns'] == baseline['edge_ns'] == row['previous_ns']+gap and
          irq['entry_ns'] == irq['receipt_ns'] == irq['edge_ns']+lag and irq['pc'] == pc and
          row['request_ns'] == irq['entry_ns']+6, f'Review IRQ prediction at {q} ns')


def normalized(stats):
    result = clock.simulated(stats)
    result['kernel_ps'] = result.pop('rtl_ps' if 'rtl_ps' in result else 'systemc_ps')
    return result


def capture(root, q):
    case = root/str(q)
    case.mkdir()
    dtb = clock.hardware(root,q)
    clock.invoke(case/'systemc', SYSTEMC, dtb, q, pins=True)
    clock.invoke(case/'direct', DIRECT['emulator'], dtb, q, direct=DIRECT['direct'], pins=True)


def audit(root, q, read_only):
    case = root/str(q)
    first, second = case/'systemc', case/'direct'
    stats = []
    for folder in (first,second):
        s = clock.audit(folder,q,HORIZON,read_only=read_only)
        accelerate.ls.inspect_windows(folder,s,0)
        stats.append(normalized(s))
    clock.compare(first,second)
    check(stats[0] == stats[1], f'Clock totals differ at {q} ns')
    if q in (10,3990):
        clock.compare(ARCHIVE/('aligned' if q==3990 else 'reference-10ns'),first)
    return stats[0]


def describe(root, q, ref, stats):
    folder = root/str(q)/'systemc'
    first = stats['interrupts'][0]
    transfers = list(clock.transfer_lines(folder))
    index = first['bus_row']-1
    start = int(transfers[index].split()[1])
    previous = int(transfers[index-1].split()[2])//1000
    check(previous < first['edge_ns'] <= first['entry_ns'] <= start, 'Unexpected IRQ order')
    return dict(interval_ns=q, syncs=stats['syncs'], insns=stats['insns'], wait_ns=stats['wait_ns'],
                idle_ns=stats['idle_ns'], previous_ns=previous, first=first, request_ns=start,
                ticks=[x['tick'] for x in stats['interrupts']],
                match=clock.reference_match(root/'1/systemc', folder,ref,stats),
                sha256={k:digest(folder/k) for k in clock.observations(folder)} |
                       {'transfers':sha256(b''.join(transfers)).hexdigest()})


def run(root, read_only):
    inputs = root/'inputs.json'
    if read_only:
        identity = json.loads(inputs.read_text())
    else:
        root.mkdir(parents=True)
        identity = {f.name:digest(f) for f in (clock.DTB,clock.FW,clock.ENTRY,clock.RTL,
                                                SYSTEMC,DIRECT['emulator'],DIRECT['direct'])}
        inputs.write_text(json.dumps(identity,indent=2)+'\n')
        capture(root,1)
    ref = audit(root,1,read_only)
    calibration = clock.propose_interval(root/'1/systemc',ref)
    check(identity['firmware.elf'] == 'e0230ddac0ee758ce4db1706dcdafdef528c0660d112933c265633e0243d8c99',
          'Prediction requires the original compute loop')
    rows = []
    for q in intervals(calibration['candidate_ns']):
        if q != 1 and not read_only:
            capture(root,q)
        current = ref if q == 1 else audit(root,q,read_only)
        row = describe(root,q,ref,current)
        validate(row,calibration['candidate_ns'],ref['interrupts'][0])
        rows.append(row)
    result = dict(inputs=identity,calibration=calibration,rows=rows)
    summary = root/'summary.json'
    if read_only:
        check(result == json.loads(summary.read_text()), 'Changed IRQ study')
    else:
        summary.write_text(json.dumps(result,indent=2)+'\n')
    return result


def report(result):
    print('Interval   Receipt    PC       GP0    Read     Counter ticks     Full match')
    for row in result['rows']:
        irq = row['first']
        print(f"{row['interval_ns']:8} {irq['receipt_ns']:9} {irq['pc']:>7} {row['request_ns']:6}"
              f" {irq['read_ns']:7}   {str(row['ticks']):20} {row['match']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument('--output', type=Path)
    action.add_argument('--verify', type=Path)
    action.add_argument('--report', type=Path)
    args = parser.parse_args()
    if args.report:
        report(json.loads(args.report.read_text()))
        return
    if args.output:
        os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
    report(run((args.output or args.verify).resolve(), bool(args.verify)))


if __name__ == '__main__':
    main()
