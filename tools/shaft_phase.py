"""Offline sensitivity of a recorded turn to its two bracketing RPM samples."""
import argparse
from bisect import bisect_left
from decimal import Decimal
import json
from pathlib import Path
from statistics import median

from shaft import END, LOSS, STEP, WIDTH, capture, check, coast_fixture, shaft_edges


def crossings(rows, previous_only):
    # Work in RPM-samples. One turn at a 200 Hz sample rate costs 12,000.
    # Invert the cumulative integral at each turn, independent of the
    # fixture's floating-point remainder and interpolation implementation.
    rpm = [Decimal(5200)] + [Decimal(str(r['rpm'])) for r in rows]
    check(all(v.is_finite() and 0 <= v < 12000 for v in rpm), 'Invalid RPM sample')
    totals = [Decimal(0)]
    for left,right in zip(rpm,rpm[1:]):
        totals.append(totals[-1]+(left if previous_only else (left+right)/2))
    times = []
    for turn in range(12000,int(totals[-1])+1,12000):
        end = bisect_left(totals,turn)
        fraction = (turn-totals[end-1])/(totals[end]-totals[end-1])
        times.append((end-1)*STEP+round(fraction*STEP))
    return times, totals[-1]


def measure(rows, stop):
    check(0 < stop <= len(rows)*STEP, 'Observation beyond recording')
    ref,base = crossings(rows,False)
    alt,held = crossings(rows,True)
    check(ref==list(shaft_edges(rows)), 'Independent interpolation differs from replay')
    check(2*(held-base)==5200-Decimal(str(rows[-1]['rpm'])), 'Integrated phase mismatch')
    ref = [x for x in ref if x<stop]
    alt = [x for x in alt if x<stop]
    check(ref and alt, 'No complete turn')
    # Match by ordinal from the shared phase origin. A nearest-time match
    # can hide an extra turn at the end of the observation.
    changes = [b-a for a,b in zip(ref,alt)]
    worst = max(range(len(changes)),key=lambda i:abs(changes[i]))
    return dict(stop_ns=stop, replay_rises=len(ref), held_rises=len(alt),
                matched=len(changes), median_abs_ns=median(map(abs,changes)),
                min_ns=min(changes), max_ns=max(changes),
                worst_turn=worst+1, replay_ns=ref[worst], held_ns=alt[worst],
                changed_rise_windows=sum(a//STEP!=b//STEP for a,b in zip(ref,alt)),
                changed_fall_windows=sum((a+WIDTH)//STEP!=(b+WIDTH)//STEP
                                         for a,b in zip(ref,alt) if max(a,b)+WIDTH<stop),
                last_replay_ns=ref[-1], last_held_ns=alt[-1])


def study(build):
    exe = build/'dynamics/tern-bench'
    roll,cut = (capture(exe,name)[1] for name in ('roll','cut'))
    stop,loss = (coast_fixture(flag) for flag in (False,True))
    return {name:measure(rows,end) for name,rows,end in (
        ('constant',[dict(rpm=5200)]*2000,END), ('roll',roll,END),
        ('cut_before_limit',cut[:371],371*STEP), ('cut_full',cut,END),
        ('bench_stop',stop,END), ('bench_before_loss',loss[:320],LOSS))}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build',type=Path)
    print(json.dumps(study(parser.parse_args().build),indent=2))
