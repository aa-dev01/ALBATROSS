#!/usr/bin/env python3
"""Step Tern and the stock SPI controller in separate processes, one conversion at a time."""
import argparse
import csv
from contextlib import ExitStack
from dataclasses import dataclass
from hashlib import blake2s, sha256
import json
from math import ceil, isfinite
from pathlib import Path
from statistics import median
import struct
from time import monotonic_ns

from avionics import DEVICES, ROOT, capture, inputs
from imu import check
from level0 import Link

PERIOD = 5_000_000_000  # picoseconds
DRAIN = 10_000_000
COUNT = 2000


@dataclass(frozen=True)
class Effects:
    miss: int = 0  # acquisition tick, zero disables
    noise: bool = False
    drift: bool = False
    seed: int = 26061948

    def convert(self, row):
        tick = int(row['tick'])
        result = []
        for i,(field,v) in enumerate(zip(DEVICES['IMU'].fields,inputs(row)['IMU'],strict=True)):
            if self.noise:
                # A bounded, repeatable perturbation in [-2,2) counts per axis.
                key = struct.pack('>III',self.seed,tick,i)
                u = int.from_bytes(blake2s(key,digest_size=4).digest(),'big') / 2**32
                v += (4*u-2)*field.step
            if self.drift and i==0:
                v += .05*row['seconds']  # synthetic roll gyro bias, degrees/s per s
            result.append(field.encode(v)[0])
        return tuple(result)


def verify(reply,tick,count,current,previous):
    """Check every event against the fixed SPI read schedule, including absent samples."""
    seq,stop,raw = reply.split(' ',2)
    base = tick*PERIOD
    check(seq==str(tick) and stop==str(base+(PERIOD if tick<count else DRAIN)),
          f'Wrong bench boundary at {tick}')
    check(raw.endswith(';'),'Truncated event sequence')
    records = iter(raw[:-1].split(';'))

    def expect(offset,key,value):
        wanted = f'{base+1000*offset},{key},{value}'
        actual = next(records,None)
        if wanted!=actual:
            raise ValueError(f'Tick {tick} expected {wanted}, got {actual}')

    if current is not None:
        expect(0,'drdy',1)
    expect(1020,'select',1)
    status = 3 if current is not None else (1 if previous is not None else 0)
    axes = current or previous or (0,)*6
    frame = struct.pack('>B6h',status,*axes)
    received = bytearray()
    for i,byte in enumerate(frame):
        start = 1100+420*i
        for bit in range(8):
            # The first command bit is high. All following MOSI bits are low.
            expect(start+40*bit,'sample',2*int(i==bit==0) | ((byte>>(7-bit))&1))
        expect(start+340,'rx_request',12)
        expect(start+350,'rx_response',byte)
        returned = next(records,None)
        check(returned==f'{base+1000*(start+350)},returned,{byte}',f'Bad host byte at {tick}')
        received.append(int(returned.split(',')[2]))
    expect(6510,'select',0)
    if current is not None:
        expect(6510,'drdy',0)
    expect(6550,'ready_after',0)
    check(next(records,None) is None,'Extra event')
    return struct.unpack('>B6h',received)


def run(build,lab,clock,count,effects,out,reference):
    check(1<=count<=COUNT and clock in ('park','full'),'Invalid stream settings')
    check(0<=effects.miss<count,'Missed acquisition would not be published')
    out.mkdir(parents=True)
    world_cmd = [build/'dynamics/tern-bench','roll','--step-sources']
    bench_cmd = [build/'board/imu-bench',lab/'vzlab_spi_native.so',build/'board/libtern-imu.so',clock,str(count)]
    samples,elapsed = [],[]
    pending = last = None
    with ExitStack() as stack:
        def file(name):
            return stack.enter_context((out/name).open('xb'))
        src,wire = file('private.csv'),file('events.log')
        world = Link(stack,world_cmd,file('world.stderr'))
        board = Link(stack,bench_cmd,file('spi.stderr'))
        header = world.receive()
        src.write((header+'\n').encode())
        check(header==reference[0],'Wrong world columns')
        fields = header.split(',')
        check(board.receive()==f'READY {PERIOD}','Bad SPI startup')
        for tick in range(1,count+1):
            start = monotonic_ns()
            line = world.receive(f'STEP {tick}')
            src.write((line+'\n').encode())
            check(line==reference[tick],f'Flight diverged at {tick}')
            row = dict(zip(fields,map(float,line.split(',')),strict=True))
            check(row['tick']==tick and row['seconds']==tick/200 and all(map(isfinite,row.values())),
                  f'Bad source row at {tick}')
            # The private observer owns the one-tick pipeline. This frame's
            # acquisition cannot become visible until the next boundary.
            current = pending
            pending = None if tick==effects.miss else effects.convert(row)
            op = 'EMPTY' if current is None else 'IMU '+' '.join(map(str,current))
            reply = board.receive(f'{tick} {op}')
            wire.write((reply+'\n').encode())
            data = verify(reply,tick,count,current,last)
            if current is not None:
                last = current
            samples.append(data)
            elapsed.append(monotonic_ns()-start)
        if count<COUNT:
            world.p.stdin.write(b'STOP\n')
        board.finish()
        world.finish()
    (out/'elapsed_ns.json').write_text(json.dumps(elapsed)+'\n')
    def digest(name):
        return sha256((out/name).read_bytes()).hexdigest()
    result = dict(world=digest('private.csv'),bus=digest('events.log'),ticks=count,
                  clock=clock,effects=vars(effects),total_s=sum(elapsed)/1e9,
                  median_ms=median(elapsed)/1e6,p99_ms=sorted(elapsed)[ceil(.99*count)-1]/1e6)
    (out/'summary.json').write_text(json.dumps(result,indent=2)+'\n')
    print(out.name, f"{result['total_s']:.3f} s, p99 {result['p99_ms']:.3f} ms",
          result['bus'][:12],flush=True)
    return samples,result


def recheck(out, reference, clock, n, effects):
    """Verify simulation evidence without booting the SPI controller."""
    summary = json.loads((out/'summary.json').read_text())
    check((summary['ticks'],summary['clock'],summary['effects'])==(n,clock,vars(effects)),
          'Wrong recorded settings')
    source = (out/'private.csv').read_bytes()
    check(sha256(source).hexdigest()==summary['world'] and
          source==('\n'.join(reference[:n+1])+'\n').encode('ascii'),'Source mismatch')
    rows = csv.DictReader(source.decode('ascii').splitlines())
    samples = []
    pending = last = None
    h = sha256()
    with (out/'events.log').open('rb') as log:
        for tick,r in enumerate(rows,1):
            line = log.readline()
            check(line.endswith(b'\n'),f'Incomplete record at tick {tick}')
            h.update(line)
            data = verify(line[:-1].decode('ascii'),tick,n,pending,last)
            samples.append(data)
            if pending is not None:
                last = pending
            pending = None if tick==effects.miss else effects.convert({k:float(v) for k,v in r.items()})
        check(not log.read(1) and h.hexdigest()==summary['bus'],'Trailing or changed events')
    return samples,summary


def campaign(build,lab,out,short=False,replay=False):
    if not replay:
        out.mkdir(parents=True)
    raw,_ = capture(build/'dynamics/tern-bench')
    reference = raw.decode('ascii').splitlines()
    def trial(label,clock,n,effects):
        if replay:
            return recheck(out/label,reference,clock,n,effects)
        return run(build,lab,clock,n,effects,out/label,reference)

    # Startup, ready, a missed conversion, recovery and signed measurements.
    probe = Effects(miss=2,noise=True,drift=True)
    _,full = trial('clock-full','full',6,probe)
    _,park = trial('clock-park','park',6,probe)
    check(full['bus']==park['bus'] and full['world']==park['world'],'Clock traces disagree')
    n = 210 if short else COUNT
    cases = {}
    for key,fx in [('clean',Effects()),('missed',Effects(miss=206))]:
        a,summary = trial(key+'-a','park',n,fx)
        b,repeat = trial(key+'-b','park',n,fx)
        check(a==b and summary['bus']==repeat['bus'] and summary['world']==repeat['world'],
              f'{key} changed on repeat')
        cases[key] = (a,summary)
    clean,missed = cases['clean'][0],cases['missed'][0]
    check(cases['clean'][1]['world']==cases['missed'][1]['world'],'Dropout changed flight')
    check([i for i,(a,b) in enumerate(zip(clean,missed,strict=True),1) if a!=b]==[207],
          'Expected one different read at tick 207')
    check(clean[206][1]>0 and missed[206][1]<0 and missed[206][0]==1,'Missing rate reversal')
    print('Tick 207 clean',clean[206],'missed',missed[206])
    if not short:
        # Keep the public study to measured words and trace identities. The
        # only differing read is stored separately alongside the clean stream.
        report = dict(words=clean,changed=207,replacement=missed[206],
                      world=cases['clean'][1]['world'],bus={k:v[1]['bus'] for k,v in cases.items()})
        data = json.dumps(report,separators=(',',':'))
        html = Path(__file__).with_suffix('.html').read_text().replace('/*DATA*/',data)
        dest = out/'stream.html'
        if replay:
            check(dest.read_text()==html,'Replay report differs from the capture')
        else:
            dest.write_text(html)
        print(dest)
    return cases


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build',type=Path,default=ROOT/'build/cloud-board')
    parser.add_argument('--lab-build',type=Path,default=ROOT/'build/zedboard')
    paths = parser.add_mutually_exclusive_group(required=True)
    paths.add_argument('--output',type=Path,help='Fresh capture directory')
    paths.add_argument('--verify',type=Path,help='Recheck an existing paired study offline')
    parser.add_argument('--ticks',type=int,choices=range(1,COUNT+1),metavar='N',
                        help='One custom run of 1 to 2000 ticks instead of the paired study')
    parser.add_argument('--clock',choices=('park','full'),default='park')
    parser.add_argument('--miss',type=int,default=0)
    parser.add_argument('--noise',action='store_true')
    parser.add_argument('--drift',action='store_true')
    parser.add_argument('--seed',type=int,default=26061948)
    args = parser.parse_args()
    fx = Effects(args.miss,args.noise,args.drift,args.seed)
    if args.verify and args.ticks is not None:
        parser.error('--verify requires a paired study')
    if args.ticks is not None:
        check(0<=args.seed<2**32,'Seed must be an unsigned 32-bit integer')
        raw,_ = capture(args.build/'dynamics/tern-bench')
        run(args.build,args.lab_build,args.clock,args.ticks,fx,args.output,raw.decode('ascii').splitlines())
    else:
        if fx!=Effects() or args.clock!='park':
            parser.error('Choose --ticks N to customize the experiment')
        campaign(args.build,args.lab_build,args.verify or args.output,replay=bool(args.verify))


if __name__=='__main__':
    main()
