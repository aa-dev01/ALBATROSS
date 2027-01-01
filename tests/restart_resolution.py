"""Cross-check observer timing and numerical results against the airborne bench."""
import csv
import io
from math import isclose
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from avionics import PACK, Trace
from signal_tape import check, encode

TRIALS = ((65000,85000), (69999,85000), (65000,89999), (69999,89999), (67500,87500))
STEPS = (5000,1000,250,50,10,1)


def bench(exe, cut, enable):
    events = [(enable,5,1)]
    for fall in range(cut-45000,120000,20000):
        for pin in range(5):
            if pin == 2 and cut-45000 < fall < cut:
                continue
            events.extend([(fall-(1300 if pin == 4 else 1500),pin,1), (fall,pin,0)])
    raw = subprocess.check_output([exe,'edges','--sources'], input=encode(sorted(events)))
    rows = list(csv.DictReader(io.StringIO(raw.decode('ascii'))))
    return [{k:float(v) for k,v in row.items()} for row in rows[:24]]


def electrical(rows, end, mean):
    check(len(rows) == 24, 'Missing bench ticks')
    trace = Trace(rows)
    before = trace.latest('Power',109_999_999)
    after = trace.latest('Power',110_000_000)
    check(before.tick == 10 and before.codes[:2] == (22200,1485), 'Previous conversion changed')
    check(after.tick == 20 and after.ready_ns == 110_000_000 and not any(after.clipped)
          and after.codes[:2] == (22200,round(end['amps_at_100ms']*100)), 'Wrong publication')
    # Negative control. Substitute the interval mean for just the acquired
    # shaft field and let the existing observer perform the conversion.
    altered = rows.copy()
    watts = (mean['amps_at_100ms']*PACK['nominal_v']-PACK['hotel_w'])*PACK['efficiency']
    altered[19] = dict(rows[19],shaft_w=watts)
    wrong = Trace(altered)
    check(wrong.latest('Power',109_999_999) == before, 'Future sample leaked')
    swapped = wrong.latest('Power',110_000_000)
    check(swapped.tick == after.tick and after.codes[1]-swapped.codes[1] in (14,15),
          'Review current bias from averaging')
    return after.codes[1], swapped.codes[1]


def verify(data, exe):
    records = {}
    for row in csv.DictReader(io.StringIO(data)):
        key = (*(int(row.pop(k)) for k in ('cut_us','enable_us','step_us')),row.pop('method'))
        check(key not in records, 'Duplicate trial')
        records[key] = {k:float(x) for k,x in row.items()}
    check(set(records) == {(c,e,d,m) for c,e in TRIALS for d in STEPS for m in ('end','mean')},
          'Unexpected trial set')
    for cut,enable in TRIALS:
        rows = bench(exe,cut,enable)
        end, mean = (records[cut,enable,5000,m] for m in ('end','mean'))
        ref = records[cut,enable,1,'mean']
        for field,value in [('shaft_j',.005*sum(r['shaft_w'] for r in rows)),
                            ('thrust_ns',.005*sum(r['thrust_n'] for r in rows)),
                            ('rpm',rows[-1]['rpm'])]:
            check(isclose(end[field],value,abs_tol=1e-8), f'Bench mismatch {field}')
        draw = (end['shaft_j']/PACK['efficiency']+.12*PACK['hotel_w'])/3600
        check(abs(PACK['nominal_v']*PACK['capacity_ah']-draw-rows[-1]['remaining_wh']) < 1e-9,
              'Nominal energy accounting changed')
        ideal = 270*cut*1e-6 + 1125*((120000-enable)*1e-6)**2/2
        for dt in STEPS:
            # Closed sum of the restart ramp sampled at right endpoints.
            count = (120000-enable+dt-1)//dt
            ramp = 1125*dt*count*((120000-enable)-(count-1)*dt/2)*1e-12
            sampled = 270*(cut//dt)*dt*1e-6 + ramp
            for method,expected in [('end',sampled),('mean',ideal)]:
                got = records[cut,enable,dt,method]
                check(abs(got['shaft_j']-expected) < 1e-8, 'Shaft integration changed')
                check(abs(end['amps_at_100ms']-got['amps_at_100ms']-
                          (0 if method=='end' else 1125*dt*1e-6/(2*.85*22.2))) < 2e-9,
                      'Unexpected current sample')
        # Numerical regression bounds for this fixture only. Both fine
        # estimates should approach the same thrust, roll impulse and RPM.
        for field,tolerance in [('thrust_ns',2e-5), ('roll_nms',5e-6), ('rpm',.04)]:
            for dt in (10,1):
                for method in ('end','mean'):
                    check(abs(records[cut,enable,dt,method][field]-ref[field]) < tolerance,
                          f'Review convergence of {field}')
            if cut == 69999:
                check(abs(mean[field]-ref[field]) < abs(end[field]-ref[field]),
                      f'Review late cut {field}')
        check(ref['roll_nms'] < -.03 and ref['thrust_ns'] > 1, 'Check force and moment units')
        current, averaged = electrical(rows,end,mean)
        print(f'{cut}/{enable} us   current at 110 ms  {current} vs {averaged} counts')
    for enable in (85000,89999):
        check(records[65000,enable,5000,'end'] == records[69999,enable,5000,'end'],
              'Coarse endpoint no longer hides the late cut')


if __name__ == '__main__':
    source, exe = sys.argv[1:]
    data = (Path(source).read_text() if source.endswith('.csv') else
            subprocess.check_output([source],text=True))
    verify(data,exe)
