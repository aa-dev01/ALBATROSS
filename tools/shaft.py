#!/usr/bin/env python3
"""World-side one-pulse-per-turn fixture. All rpm and fault labels stay private."""
import argparse
from bisect import bisect_left
import json
from pathlib import Path

from avionics import ROOT, STEP, Trace, capture
from gnss import serial
from harness import shaft_edges
from signal_tape import END, check, observe

WIDTH = 500_000
PIVOT = 248*STEP
LOSS = 320*STEP


def coast_fixture(disconnect):
    """Prescribed speed ramp. At 1.600 s either hold 520 rpm or continue to rest."""
    floor = 520 if disconnect else 0
    return [dict(rpm=max(floor,5200-65*max(0,tick-248))) for tick in range(1,2001)]


def pulses(rises):
    for ns in rises:
        if ns<END:
            yield ns,1,1
            if ns+WIDTH<END:
                yield ns+WIDTH,1,0


def audit(events,reference,omit=None,loss=END):
    # Check the measured pairs against the independent list of mechanical turns.
    rises = []
    falling = None
    for ns,pin,level in events:
        check(pin==1 and level in (0,1),'Bad shaft sample')
        if level:
            check(falling is None,'Missing falling edge')
            rises.append(ns)
            falling = ns+WIDTH
        else:
            check(ns==falling,'Wrong pulse width')
            falling = None
    check(falling is None or falling>=END,'Missing return to idle')
    check(rises==[ns for ns in reference if ns!=omit and ns<loss],'Wrong turn or loss')
    return rises


def campaign(build,live=False,out=None):
    if out:
        out.mkdir(parents=True)
    bench = build/'board/signal-bench' if live else None
    traces = {}
    for case in ('roll','cut','stop','loss'):
        flight = case in ('roll','cut')
        if flight:
            _,rows = capture(build/'dynamics/tern-bench',case)
            uart = serial(Trace(rows).samples['GNSS'])
        else:
            rows = coast_fixture(case=='loss')
            uart = []
        reference = [t for t in shaft_edges(rows) if t<END]
        target = reference[bisect_left(reference,PIVOT)]
        loss = LOSS if case=='loss' else END
        # The disconnect experiment starts during a low interval.
        check(all(t+WIDTH<=loss or t>=loss for t in reference) or loss==END,'Loss during pulse')
        trials = []
        for drop in (False,True):
            key = case+('-omit' if drop else '-normal')
            tape = [(t,p,v) for t,p,v in pulses(reference)
                    if t<loss and not (drop and target<=t<=target+WIDTH)]
            observed,digest = observe(sorted(uart+tape),bench,out/key if out else None)
            check([e for e in observed if e[1]==0]==uart,'Serial interference')
            shaft = [e for e in observed if e[1]==1]
            rises = audit(shaft,reference,target if drop else None,loss)
            trials.append(dict(sha=digest,count=len(rises),last=rises[-1],
                               rises=[t for t in rises if 1_190_000_000<=t<1_900_000_000]))
        traces[case] = dict(target=target,rpm=round(rows[247]['rpm'],3),
                            watts=rows[247].get('shaft_w'),end=rows[-1]['rpm'] if not flight else None,
                            turns=[t for t in reference if 1_190_000_000<=t<1_900_000_000],trials=trials)
    check(traces['stop']['trials']==traces['loss']['trials'],'Different silence histories')
    html = Path(__file__).with_suffix('.html').read_text().replace('/*DATA*/',json.dumps(traces,separators=(',',':')))
    if out:
        (out/'shaft.html').write_text(html)
    return html


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build',type=Path,default=ROOT/'build/cloud')
    parser.add_argument('--systemc',action='store_true')
    parser.add_argument('--output',type=Path,required=True)
    args = parser.parse_args()
    campaign(args.build,args.systemc,args.output)
    print('8 traces verified',args.output/'shaft.html')
