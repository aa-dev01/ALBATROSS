#!/usr/bin/env python3
"""Observer-only Tern instrument experiments. No guest, register map or aircraft transport."""
import argparse
from bisect import bisect_right
import csv
from dataclasses import asdict, dataclass
from hashlib import sha256
import io
import json
from math import cos, degrees, isfinite, sin
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
STEP = 5_000_000  # ns
BYTE = 8_000      # ns, synthetic 1 MHz transfer
PACK = json.loads((ROOT/'dynamics/tern/design.json').read_text())['pack']


@dataclass(frozen=True)
class Field:
    name: str
    unit: str
    step: float
    bits: int = 16
    signed: bool = True

    def encode(self, value):
        raw = round(value/self.step)
        end = 1 << (self.bits - int(self.signed))
        bounded = min(end-1, max(-end if self.signed else 0, raw))
        return bounded, raw != bounded


@dataclass(frozen=True)
class Device:
    period: int  # source ticks, first conversion begins at period
    delay: int   # ticks from acquisition to availability
    fields: tuple


def axes(names, unit, step):
    return tuple(Field(name, unit, step) for name in names)


DEVICES = {
    'IMU': Device(1, 1, axes(('Roll','Pitch','Yaw'), '°/s', 1/64)
                  + axes(('Forward','Right','Down'), 'm/s²', 1/256)),
    'Pitot': Device(4, 4, (Field('Differential','Pa',.25),)),
    'Barometer': Device(4, 6, (Field('Static','Pa',.25,20,False),)),
    'Compass': Device(8, 2, axes(('Forward','Right','Down'), 'µT', .01)),
    'GNSS': Device(40, 24, (Field('Latitude','°',1e-7,32),Field('Longitude','°',1e-7,32),
                            Field('Altitude ASL','m',.01,32)) + axes(('North','East','Down'),'m/s',.01)),
    'Power': Device(10, 2, (Field('Voltage','V',.001,16,False),Field('Current','A',.01),
                            Field('Shaft','rpm',1,16,False))),
}


def magnetic_field(roll, pitch, yaw):
    # Synthetic NED field in microtesla. Rotate into the body, aligned with the IMU.
    n,e,d = 18., 2., 46.
    x,y = n*cos(yaw)+e*sin(yaw), e*cos(yaw)-n*sin(yaw)
    x,z = x*cos(pitch)-d*sin(pitch), d*cos(pitch)+x*sin(pitch)
    return x, y*cos(roll)+z*sin(roll), z*cos(roll)-y*sin(roll)


def inputs(r):
    v = PACK['nominal_v']
    return {
        'IMU': tuple(degrees(r[k]) for k in ('p_rad_s','q_rad_s','r_rad_s'))
               + (r['ax'],r['ay'],r['az']),
        'Pitot': (r['total_pa']-r['static_pa'],),
        'Barometer': (r['static_pa'],),
        'Compass': magnetic_field(r['bank_rad'],r['pitch_rad'],r['heading_rad']),
        'GNSS': tuple(r[k] for k in ('lat_deg','lon_deg','asl_m','vn','ve','vd')),
        'Power': (v,(r['shaft_w']/PACK['efficiency']+PACK['hotel_w'])/v,r['rpm']),
    }


@dataclass(frozen=True)
class Sample:
    tick: int
    ready_ns: int
    codes: tuple
    clipped: tuple


class Trace:
    def __init__(self, rows, suppress=None):
        self.samples = {d: [] for d in DEVICES}
        for tick,r in enumerate(rows,1):
            values = inputs(r)
            if r['tick'] != tick or r['seconds'] != tick/200 or not all(map(isfinite,r.values())):
                raise ValueError(f'Bad source at tick {tick}')
            for name,device in DEVICES.items():
                if tick % device.period or (name,tick) == suppress:
                    continue
                pairs = [f.encode(v) for f,v in zip(device.fields,values[name],strict=True)]
                codes,clipped = zip(*pairs)
                self.samples[name].append(Sample(tick,(tick+device.delay)*STEP,codes,clipped))
        self.end_ns = len(rows)*STEP
        self.ready = {k:[s.ready_ns for s in seq] for k,seq in self.samples.items()}

    def latest(self, name, ns):
        if not 0 <= ns <= self.end_ns:
            raise ValueError('Outside the recorded world')
        # A publication exactly on a byte boundary wins this experimental tie.
        index = bisect_right(self.ready[name],ns)-1
        return None if index < 0 else self.samples[name][index]

    def read_roll(self, start_ns, hold, width=BYTE, gap=0):
        spacing = width+gap
        if start_ns < 0 or start_ns+2*spacing+width > self.end_ns:
            raise ValueError('Incomplete transaction')
        high = self.latest('IMU', start_ns+spacing)
        low = high if hold else self.latest('IMU', start_ns+2*spacing)
        if high is None or low is None:
            return None
        # Observer labels never form part of the simulated data word.
        return high.tick, low.tick, (high.codes[0] & ~255) | (low.codes[0] & 255)


def capture(exe,scenario='roll'):
    cmd = [exe,scenario,'--sources']
    raw = subprocess.check_output(cmd)
    if raw != subprocess.check_output(cmd):
        raise ValueError(f'Nonrepeatable Tern {scenario}')
    rows = [{k:float(v) for k,v in row.items()} for row in csv.DictReader(io.StringIO(raw.decode()))]
    if len(rows) != 2000:
        raise ValueError(f'Incomplete {scenario}')
    return raw,rows


def lab_timing(lines):
    """First three stock bytes, starting on assertion of the busy bit. Times in ps."""
    if len(lines) != 53:
        raise ValueError('Expected idle, select and three complete bytes')
    rows = [dict(item.split('=') for item in line.split()[1:]) for line in lines]
    times = [int(r['ps']) for r in rows]
    if (any(b<=a for a,b in zip(times,times[1:])) or rows[0]['cs']!='1'
            or any(r['cs']!='0' for r in rows[1:]) or rows[1]['sclk']!='0'):
        raise ValueError('Invalid selection or timestamps')
    half = times[3]-times[2]
    for i in range(3):
        start = 2+17*i
        for j,r in enumerate(rows[start:start+17]):
            if (int(r['sclk']) != j%2 or int(r['status']) != (18 if j==16 else 17)
                    or int(r['count']) != i+(j==16) or times[start+j]-times[start] != j*half):
                raise ValueError('Invalid clock, transfer status or byte count')
    gap = times[19]-times[18]
    if gap != times[36]-times[35] or half%1000 or gap%1000:
        raise ValueError('Expected uniform gaps and whole nanoseconds')
    return 16*half//1000, gap//1000


def crossing(trace):
    seq = trace.samples['IMU']
    return next((a,b) for a,b in zip(seq,seq[1:]) if b.tick>200 and a.codes[0]<0<b.codes[0])


def experiment(trace, missed=None):
    old,new = crossing(trace)
    t = new.ready_ns
    def sweep(width,gap):
        # Keep the last 10 ns before each tie. Never use payload from the lab fixture.
        dt = width+gap
        phases = [-3*dt,-2*dt-10,-2*dt,-3*dt//2,-dt-10,-dt,0]
        reads = [dict(offset=p,live=trace.read_roll(t+p,False,width,gap),
                      held=trace.read_roll(t+p,True,width,gap)) for p in phases]
        if missed is not None:
            for read in reads:
                read['missed'] = missed.read_roll(t+read['offset'],False,width,gap)
        return dict(width=width,gap=gap,reads=reads)
    lines = (ROOT/'docs/evidence/tern-spi.log').read_text().splitlines()
    profiles = [sweep(BYTE,0),sweep(*lab_timing(lines))]
    rack = {}
    for name,d in DEVICES.items():
        s = trace.latest(name,t)
        rack[name] = dict(sample=asdict(s),fields=[asdict(f) for f in d.fields],
                          period=d.period,delay=d.delay)
    return dict(edge=t,step=STEP,prior=asdict(old),rack=rack,profiles=profiles)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build',type=Path,default=ROOT/'build/cloud')
    parser.add_argument('--output',type=Path,required=True)
    args = parser.parse_args()
    raw,rows = capture(args.build/'dynamics/tern-bench')
    trace = Trace(rows)
    _,new = crossing(trace)
    case = experiment(trace,Trace(rows,('IMU',new.tick)))
    case['source_sha256'] = sha256(raw).hexdigest()
    out = args.output
    out.mkdir(parents=True)
    (out/'roll.csv').write_bytes(raw)
    with (out/'conversions.csv').open('x',newline='') as f:
        writer = csv.writer(f)
        writer.writerow(['device','sample_tick','ready_ns','within_recording','field','unit','code','clipped'])
        for name,seq in trace.samples.items():
            for s in seq:
                for field,code,clip in zip(DEVICES[name].fields,s.codes,s.clipped,strict=True):
                    writer.writerow([name,s.tick,s.ready_ns,int(s.ready_ns<=trace.end_ns),
                                     field.name,field.unit,code,int(clip)])
    data = json.dumps(case,allow_nan=False,indent=2)
    (out/'case.json').write_text(data+'\n')
    template = Path(__file__).with_suffix('.html').read_text()
    (out/'avionics.html').write_text(template.replace('/*CASE*/',data))
    print(out/'avionics.html')


if __name__ == '__main__':
    main()
