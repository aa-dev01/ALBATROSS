#!/usr/bin/env python3
"""Package a clock study into a network-free, interactive trace inspector."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import re


def transactions(folder, case):
    files = {}
    for name in ('bus.log', 'bus.log.clock', 'irq.txt', 'uart.log'):
        raw = (folder / name).read_bytes()
        if sha256(raw).hexdigest() != case['sha256'][name]:
            raise ValueError(f'Changed evidence in {folder / name}')
        files[name] = raw.decode().splitlines()
    transfers = (row.split() for row in files['bus.log.clock'] if row.startswith('GP0 '))
    records = (dict(re.findall(r'(\w+)=(\S+)', row)) for row in files['bus.log'] if row.startswith('BUS '))
    result = []
    for (_, start, ps), bus in zip(transfers, records, strict=True):
        if bus['ps'] != ps or int(bus['n']) != len(result) + 1:
            raise ValueError('Bus records do not match clock observations')
        result.append([int(start), int(ps)//1000, bus['op'], bus['addr'], bus['data']])
    if len(result) != case['stats']['transactions']:
        raise ValueError('Missing transactions')
    return result


def page(source):
    summary = json.loads((source / 'summary.json').read_text())
    traces, choices, budget = [], {}, {}
    for name, case in summary['cases'].items():
        if not name.startswith('irq-'):
            budget[name] = dict(stats=case['stats'], timing=case['timing'])
            continue
        rows = transactions(source / case['reference'], case)
        if rows not in traces:
            traces.append(rows)
        choices[case['quantum_ns']] = dict(
            trace=traces.index(rows), irq=case['stats']['interrupts'], syncs=case['stats']['syncs'],
            match=case['matches_1ns'], boots=sum(t['n'] for t in case['timing'].values()),
            ms=case['timing']['baseline-clean']['median_wall_ns']/1e6)
    payload = dict(traces=traces, choices=choices, budget=budget, load=summary['load'],
                   candidate=summary['proposal']['candidate_ns'])
    template = Path(__file__).with_name('clock_report.html').read_text()
    data = json.dumps(payload, separators=(',', ':')).replace('<', r'\u003c')
    return template.replace('/*CLOCK_DATA*/', data)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='Complete directory from clock_study.py')
    parser.add_argument('output', type=Path, help='Standalone HTML destination')
    args = parser.parse_args()
    args.output.write_text(page(args.source))
