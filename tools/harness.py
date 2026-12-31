#!/usr/bin/env python3
"""Replay fixed Tern pulse recordings and audit a separate stock I2C timing probe."""
import argparse
import csv
from hashlib import sha256
import io
import json
from math import degrees
from pathlib import Path
import subprocess

from avionics import ROOT, STEP, Trace, capture

BUS = ('fast', 'slow', 'extended')
LENGTHS = (3, 4, 7, 5)
EVIDENCE = ROOT/'docs/evidence/i2c'
NAMES = ('elevator', 'left', 'right', 'rudder', 'motor')
BOOT = (1500, 1500, 1500, 1500, 1300)  # airborne, already running
MODES = {'early': -1, 'tie': 0, 'late': 1, 'lost': None}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def stimulus(shift):
    """Fixed 50 Hz bench pulses in us. Only the first right deflection changes."""
    for frame in range(1, 500):
        for ch, name in enumerate(NAMES):
            delta = shift if name == 'right' and frame == 50 else 0
            if delta is None:
                continue
            fall = frame*20000 + delta
            width = 1560 if 50 <= frame < 60 and name in ('left','right') else BOOT[ch]
            yield name, fall-width, fall


def decode(pulses, grid=False):
    """Apply falling edges in [start,end), or round up for the grid control."""
    slots = {}
    last = dict.fromkeys(NAMES,0)
    for name,rise,fall in pulses:
        require(name in last and type(rise) is int and type(fall) is int, 'Invalid edge')
        require(last[name] < rise < fall < 10_000_000, 'Overlapping or unordered pulses')
        require(1000 <= fall-rise <= 2000, 'Pulse outside range')
        require(fall-last[name] <= 45000, 'Outside the single-loss experiment')
        last[name] = fall
        at = ((fall+4999)//5000)*5000 if grid else fall
        index,offset = divmod(at,5000)
        require((index,name) not in slots, 'Multiple pulses in one interval')
        slots[index,name] = offset,fall-rise
    held = dict(zip(NAMES,BOOT,strict=True))
    require(min(last.values()) >= 9_955_000, 'Truncated pulse train')
    for index in range(2000):
        record = [index+1]
        for name in NAMES:
            offset,width = slots.get((index,name),(0,held[name]))
            held[name] = width
            record.extend((offset,width))
        yield tuple(record)


def tape(pulses,grid=False):
    return ''.join(' '.join(map(str,row))+'\n' for row in decode(pulses,grid)).encode('ascii')


def flight(exe, shift, grid=False, out=None):
    pulses = list(stimulus(shift))
    commands = tape(pulses,grid)
    cmd = [exe,'pulses','--sources']
    raw = subprocess.check_output(cmd,input=commands,timeout=15)
    require(raw==subprocess.check_output(cmd,input=commands,timeout=15), 'Flight changed on replay')
    if out:
        out.mkdir()
        (out/'pulses.csv').write_text('channel,rise_us,fall_us\n'+''.join(
            f'{name},{rise},{fall}\n' for name,rise,fall in pulses))
        (out/'targets.txt').write_bytes(commands)
        (out/'private.csv').write_bytes(raw)
    rows = [{k:float(v) for k,v in row.items()} for row in csv.DictReader(io.StringIO(raw.decode()))]
    require(len(rows)==2000, 'Short replay')
    return raw,rows,Trace(rows)


def shaft_edges(rows):
    # One rising edge per turn. Estimate interval rpm by averaging its endpoints.
    phase,prev = 0.,5200.
    for index,row in enumerate(rows):
        turns = (prev+row['rpm'])/24000
        require(row['rpm'] >= 0 and 0 <= turns < 1, 'Outside tachometer experiment')
        if phase+turns >= 1:
            yield index*STEP + round(STEP*(1-phase)/turns)
        phase = (phase+turns)%1
        prev = row['rpm']


def changes(base,alt):
    """First differing delivered code per instrument, before bus/serial transfer."""
    result = {}
    for name,seq in base.samples.items():
        size = 2 if name=='Power' else len(seq[0].codes)
        result[name] = next((a.ready_ns//STEP for a,b in zip(seq,alt.samples[name],strict=True)
                             if a.ready_ns<=base.end_ns and a.codes[:size]!=b.codes[:size]), None)
    return result


def compare(exe,out=None):
    reference,_ = capture(exe)
    runs = {}
    for grid in (False,True):
        for key,shift in MODES.items():
            name = ('grid_' if grid else '')+key
            runs[name] = flight(exe,shift,grid,out/name if out else None)
    raw,rows,base = runs['tie']
    trimmed = b''.join(line.rsplit(b',',2)[0]+b'\n' for line in raw.splitlines())
    require(reference==trimmed and runs['grid_early'][0]==runs['grid_tie'][0]==raw,
            'Pulse control diverged from Tern roll')
    require(runs['grid_lost'][0]==runs['lost'][0], 'Grid changed the missing pulse control')
    nominal_edges = list(shaft_edges(rows))
    cases = {}
    for name,(log,world,trace) in runs.items():
        require(world[:199]==rows[:199], 'Flight changed before pulse')
        edges = list(shaft_edges(world))
        max_shift = max(abs(a-b) for a,b in zip(nominal_edges,edges,strict=True))
        if out:
            (out/name/'shaft_ns.txt').write_text(''.join(f'{ns}\n' for ns in edges))
        # Replay zoom around the pulse. Each row is an end-of-step measurement.
        samples = []
        for tick in range(196,253):
            r = world[tick-1]
            gyro = trace.latest('IMU',tick*STEP)
            samples.append([round(18*r['left_norm'],6), round(-18*r['right_norm'],6),
                            round(degrees(r['p_rad_s']),6), gyro.codes[0]])
        cases[name] = dict(shift=MODES[name.removeprefix('grid_')], rows=samples, first=changes(base,trace),
                           edges=len(edges), maxShiftNs=max_shift, sha=sha256(log).hexdigest())
    return cases


def audit(mode,raw):
    """Reconstruct every pointer read and verify pins against the stock register bank."""
    require(mode in BUS and raw.endswith(b'\n'), 'Invalid capture')
    header,*body = raw.decode('ascii').splitlines()
    require(header=='request_ps,terminal_poll_ps,op,status,error,count,bits,n,rises_ps', 'Bad header')
    lines = iter(body)
    tick = 2_500_000 if mode=='fast' else 10_000_000
    total,prev = 0,0
    durations = []
    first = None
    address = None
    for length in LENGTHS:
        values = [0xa7,1,37,54,71,88,105][:length]
        ops = [(1,0),(3,0xa4),(3,0),(1,0),(3,0xa5)]
        ops.extend((5 if i==length-1 else 4,v) for i,v in enumerate(values))
        ops.append((2,0))
        for index,(op,value) in enumerate(ops):
            line = next(lines,None)
            require(line is not None, 'Incomplete trial')
            fields,edges = line.rsplit(',',1)
            start,stop,command,status,error,count,bits,n = map(int,fields.split(','))
            rises = list(map(int,edges.split()))
            require(prev<start<stop and command==op and n==len(rises), 'Wrong order')
            require(all(start<t<stop for t in rises), 'Edge outside request')
            prev = stop
            if index==0:
                begin = start
                if first is None:
                    first = start
            if address is None and op==3:
                address = [t-start for t in rises]
            if mode=='slow' and op==3:
                # The fifth rise is early because the controller releases SCL on timeout.
                require((status,error,count,n,bits)==(4,3,0,5,21) and
                        address==[5010000,15010000,25010000,35010000,40980000] and
                        next(lines,None) is None, 'Expected aborted address')
                return dict(address=address, elapsed=stop-first, lengths=[], count=0)
            total += int(op>=3)
            require((status,error,count)==(2 if op==2 else 18,0,total), 'Wrong terminal status')
            require(n==(9 if op>=3 else 0) and bits==2*value+int(op==5), 'Unexpected data or ACK')
            require(all(b-a==tick for a,b in zip(rises,rises[1:])), 'Unexpected clock period')
        durations.append(prev-begin)
    require(next(lines,None) is None and mode!='slow', 'Unexpected completion')
    return dict(address=address, elapsed=prev-first, lengths=durations, count=total)


def study(build,out,lab=None):
    out.mkdir(parents=True)
    data = {}
    for mode in BUS:
        if lab:
            cmd = [build/'board/i2c-timing',lab/'vzlab_i2c_native.so',lab/'vzlab_i2c_device_native.so',mode]
            raw = subprocess.check_output(cmd,timeout=15)
            require(raw==subprocess.check_output(cmd,timeout=15), 'Nonrepeatable I2C run')
        else:
            raw = (EVIDENCE/(mode+'.csv')).read_bytes()
        data[mode] = audit(mode,raw)
        (out/(mode+'.csv')).write_bytes(raw)
    cases = compare(build/'dynamics/tern-bench',out)
    render(data,cases,out/'harness.html')
    print(json.dumps(data,indent=2))
    for name,case in cases.items():
        print(name,case['first'],case['rows'][207-196],case['edges'])


def render(bus,cases,dest):
    data = json.dumps(dict(bus=bus,cases=cases),separators=(',',':'))
    dest.write_text(Path(__file__).with_suffix('.html').read_text().replace('/*DATA*/',data))


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build',type=Path,default=ROOT/'build/cloud')
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--lab-build',type=Path,help='Capture live I2C controls instead of using retained trials')
    args = parser.parse_args()
    study(args.build,args.output,args.lab_build)
