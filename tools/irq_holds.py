"""When can an intermediate diagnostic hold change the program it measures?"""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools import irq_alignment as scan
from tools.clock_study import check, digest

clock = scan.clock
ls = scan.accelerate.ls
QUANTA = (1000,3990,3991,3993,4001)
PERIODS = (0,8,10,25,5000)
DRIVERS = (('systemc',scan.SYSTEMC,None),
           ('direct',scan.DIRECT['emulator'],scan.DIRECT['direct']))


def capture(root):
    root.mkdir(parents=True)
    identity = {f.name:digest(f) for f in (clock.DTB,clock.FW,clock.ENTRY,clock.RTL,
                                            scan.SYSTEMC,*scan.DIRECT.values())}
    (root/'inputs.json').write_text(json.dumps(identity,indent=2)+'\n')
    for q in QUANTA:
        dtb = clock.hardware(root,q)
        for period in PERIODS:
            case = root/f'{q}-{period}'
            case.mkdir()
            for label,emu,driver in DRIVERS:
                clock.invoke(case/label,emu,dtb,q,period=period,pins=True,direct=driver,
                             step=lambda *args:None)


def decode(case,q,period,read_only):
    first,second = (case/label for label,_,_ in DRIVERS)
    results = []
    for path in (first,second):
        stats = clock.audit(path,q,scan.HORIZON,period=period,read_only=read_only)
        windows = ls.inspect_windows(path,stats,period)
        results.append((scan.normalized(stats),windows))
    clock.compare(first,second)
    check(results[0] == results[1] and ls.messages(first)==ls.messages(second),
          f'Clock or hold mismatch at {case.name}')
    return results[0]


def analyze(root,read_only):
    inputs = json.loads((root/'inputs.json').read_text())
    reference = json.loads((ROOT/'docs/evidence/irq-alignment.json').read_text())
    # Compilers and builds can differ. Keep their hashes in the report,
    # require the same guest and check each new continuous observation below.
    check(inputs['firmware.elf']==reference['inputs']['firmware.elf'], 'Different diagnostic')
    controls = {r['interval_ns']:r for r in reference['rows']}
    rows = []
    for q in QUANTA:
        base = root/f'{q}-0/systemc'
        for period in PERIODS:
            case = root/f'{q}-{period}'
            path = case/'systemc'
            stats,windows = decode(case,q,period,read_only)
            if not period:
                baseline = stats
                for name in clock.observations(path):
                    check(digest(path/name)==controls[q]['sha256'][name], 'Changed continuous control')
            same = clock.reference_match(base,path,baseline,stats)
            if same and period:
                ls.equivalent(base,path,period)
            rows.append(dict(interval_ns=q,hold_ns=period,same=same,
                             ticks=[irq['tick'] for irq in stats['interrupts']],
                             entries=[irq['entry_ns'] for irq in stats['interrupts']],
                             pc=stats['interrupts'][0]['pc'],syncs=stats['syncs'],windows=windows,
                             sha256={k:digest(path/k) for k in clock.observations(path)} |
                                    {'transfers':sha256(b''.join(clock.transfer_lines(path))).hexdigest()}))
    return dict(inputs=inputs,rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument('--output',type=Path)
    action.add_argument('--verify',type=Path)
    action.add_argument('--report',type=Path)
    args = parser.parse_args()
    if args.report:
        result = json.loads(args.report.read_text())
    else:
        root = (args.output or args.verify).resolve()
        if args.output:
            os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
            capture(root)
        result = analyze(root,bool(args.verify))
        summary = root/'summary.json'
        if args.output:
            summary.write_text(json.dumps(result,indent=2)+'\n')
        else:
            check(result==json.loads(summary.read_text()),'Changed hold study')
    print('Sync ns   Hold ns    IRQ entries (ns)      First PC   UART ticks          Same as continuous')
    for r in result['rows']:
        print(f"{r['interval_ns']:7} {r['hold_ns']:9}    {str(r['entries']):22} {r['pc']:>7}"
              f"    {str(r['ticks']):20} {r['same']}")


if __name__ == '__main__':
    main()
