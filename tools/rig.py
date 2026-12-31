#!/usr/bin/env python3
"""Replay one recorded Tern timeline on the combined host fixture. No aircraft logic."""
import argparse
import csv
from dataclasses import asdict, dataclass
from hashlib import sha256
import io
import json
from pathlib import Path
import subprocess

from avionics import ROOT, STEP, Trace, capture
import gnss
import harness
import imu_stream
import pressure
import shaft
from signal_tape import END, check, encode

DEVICES = ('Pitot','Barometer','Compass','Power')
NAMES = ('pitot','static','compass','battery')
COUNT = END//STEP
EVIDENCE = ROOT/'docs/evidence/rig'
TIMES = dict(jam_ns=[1_000_000_000,1_120_000_000],outage_ns=[1_000_000_000,1_240_000_000],
             blockage_ns=[1_000_000_000,2_400_000_000],right_frame=50,missing_acquisition=206,
             gnss_slot=gnss.FAULT_SLOT,shaft_after_ns=shaft.PIVOT,pressure_request_ns=1_999_880_000)


@dataclass(frozen=True)
class Case:
    right: str = 'tie'
    bus: str = 'clean'
    gnss_fault: str = 'clean'
    omit_shaft: bool = False
    miss: bool = False
    noise: bool = False
    drift: bool = False
    jam: bool = False
    lag: bool = False
    outage: bool = False
    blockage: bool = False
    seed: int = 26061948


def pwm(pulses):
    for name,rise,fall in pulses:
        pin = 2+harness.NAMES.index(name)
        yield rise*1000,pin,1
        yield fall*1000,pin,0


def observed_pulses(events):
    # The existing airborne mechanic resolves integer microseconds. Never round
    # a higher-resolution capture silently, even when both edges share a phase.
    active = {}
    pulses = []
    previous = (-1,-1)
    for ns,pin,level in events:
        check(2<=pin<7 and 0<=ns<END and ns%1000==0 and (ns,pin)>previous,'Invalid PWM edge')
        previous = ns,pin
        check(level in (0,1) and (pin in active)==(level==0),'Unpaired PWM edge')
        if level:
            active[pin] = ns//1000
        else:
            pulses.append((harness.NAMES[pin-2],active.pop(pin),ns//1000))
    check(not active,'Truncated PWM capture')
    return pulses


def fly(exe,pulses,case):
    cmd = [exe,'pulses','--sources']+['--'+k for k in ('jam','lag','outage') if getattr(case,k)]
    return subprocess.check_output(cmd,input=harness.tape(pulses),timeout=15)


def edge_flight(exe,events,case):
    cmd = [exe,'edges','--sources']+['--'+k for k in ('jam','lag','outage') if getattr(case,k)]
    measured = [(ns//1000,pin-2,v) for ns,pin,v in events]
    if case.right=='reenable':
        # Explicit test event, separate from the observed output pins.
        measured.append((1080000,5,1))
        measured.sort()
    return subprocess.check_output(cmd,input=encode(measured),timeout=15)


def prepare(build,case):
    exe = build/'dynamics/tern-bench'
    if case.right in ('timeout','reenable'):
        pulses = [p for p in harness.stimulus(0) if not (p[0]=='right' and p[2] in (1000000,1020000))]
        raw = edge_flight(exe,sorted(pwm(pulses)),case)
    else:
        pulses = list(harness.stimulus(harness.MODES[case.right]))
        raw = fly(exe,pulses,case)
    rows = [{k:float(v) for k,v in row.items()} for row in csv.DictReader(io.StringIO(raw.decode()))]
    check(len(rows)==COUNT,'Short Tern recording')
    # Preserve private source data. A blocked total line still sees changing static pressure.
    sensed = [dict(r) for r in rows]
    if case.blockage:
        a,b = (t//STEP for t in TIMES['blockage_ns'])
        for r in sensed[a:b]:
            r['total_pa'] = rows[a-1]['total_pa']
    sensors = Trace(sensed)
    effect = imu_stream.Effects(206 if case.miss else 0,case.noise,case.drift,case.seed)
    imu = {}
    for sample in sensors.samples['IMU']:
        if sample.tick!=effect.miss and sample.ready_ns<=END:
            imu[sample.ready_ns] = effect.convert(sensed[sample.tick-1])
    updates = {}
    for slot,name in enumerate(DEVICES):
        for s in sensors.samples[name]:
            if s.ready_ns>END:
                break
            n = (1,1,3,2)[slot]
            check(not any(s.clipped[:n]),'Saturated slow sensor')
            code = s.codes[0] if n==1 else int.from_bytes(
                b''.join((v&65535).to_bytes(2,'big') for v in s.codes[:n]),'big')
            updates.setdefault(s.ready_ns,{})[slot] = code
    frames,conversions = [],[]
    for tick in range(1,COUNT+1):
        ns = tick*STEP
        slow = updates.get(ns,{})
        mask = 16*int(ns in imu)+sum(1<<slot for slot in slow)
        frames.append(' '.join(map(str,(tick,mask,*imu.get(ns,()),*slow.values())))+'\n')
        for slot,code in slow.items():
            conversions.append([ns,NAMES[slot],code if slot else code&65535])
    uart = gnss.serial(sensors.samples['GNSS'],fault=case.gnss_fault)
    turns = [n for n in harness.shaft_edges(rows) if n<END]
    missing = next(n for n in turns if n>=shaft.PIVOT) if case.omit_shaft else None
    edges = sorted([*pwm(pulses),*uart,*shaft.pulses(t for t in turns if t!=missing)])
    payload = ''.join(frames).encode()+encode(edges)
    return dict(case=case,world=raw,rows=rows,sensors=sensors,imu=imu,slow=conversions,
                turns=turns,missing=missing,edges=edges,payload=payload)


def audit_lines(build,trial,edges):
    check(edges==trial['edges'],'Discrete trace differs')
    case = trial['case']
    pwm_edges = [e for e in edges if e[1]>=2]
    pulses = observed_pulses(pwm_edges)
    replay = edge_flight(build/'dynamics/tern-bench',pwm_edges,case)
    check(replay==trial['world'],'Flight from observed pulses diverged')
    frames = gnss.audit(trial['sensors'].samples['GNSS'],[e for e in edges if e[1]==0],
                        gnss.PHASE,False,case.gnss_fault)
    rises = shaft.audit([e for e in edges if e[1]==1],trial['turns'],trial['missing'])
    return len(pulses),len(frames),len(rises)


def split(raw):
    spi,slow,edges = [],[],[]
    check(raw.endswith(b'\n'),'Truncated rig log')
    for line in raw.decode('ascii').splitlines():
        if line.startswith('SPI '):
            spi.append(line[4:])
        else:
            ps,key,value = line.split(',')
            if key.startswith('pin'):
                ns,rem = divmod(int(ps),1000)
                edge = ns,int(key[3:]),int(value)
                check(rem==0 and line==f'{ns*1000},pin{edge[1]},{edge[2]}','Malformed pin')
                edges.append(edge)
            else:
                slow.append(line)
    bus = pressure.parse(('\n'.join([pressure.HEADER,*slow])+'\n').encode())
    return spi,bus,edges


def verify(build,trial,raw):
    spi,bus,edges = split(raw)
    check(len(spi)==COUNT,'Incomplete SPI')
    previous = None
    for tick,reply in enumerate(spi,1):
        current = trial['imu'].get(tick*STEP)
        imu_stream.verify(reply,tick,COUNT,current,previous)
        if current is not None:
            previous = current
    reads = pressure.audit(trial['case'].bus,bus,trial['slow'],True,pressure.ORIGIN)
    counts = audit_lines(build,trial,edges)
    return reads,counts


def schedule(case):
    if case.right in ('timeout','reenable'):
        return dict(TIMES,omitted_right_frames=[50,51],
                    enable_us=1080000 if case.right=='reenable' else None)
    return TIMES


def live(build,lab,out,case):
    out.mkdir(parents=True)
    trial = prepare(build,case)
    cmd = [build/'board/tern-rig',lab/'vzlab_spi_native.so',build/'board/libtern-imu.so',
           lab/'vzlab_i2c_native.so',build/'board/libtern-pressure.so','shared-'+case.bus]
    (out/'stimulus.txt').write_bytes(trial['payload'])
    (out/'private.csv').write_bytes(trial['world'])
    with (out/'rig.log').open('xb') as log,(out/'rig.stderr').open('xb') as err:
        subprocess.run(cmd,input=trial['payload'],stdout=log,stderr=err,timeout=150,check=True)
    raw = (out/'rig.log').read_bytes()
    reads,counts = verify(build,trial,raw)
    manifest = dict(case=asdict(case),schedule=schedule(case),counts=counts,reads=reads,
                    hashes={k:sha256(v).hexdigest() for k,v in (
                        ('world',trial['world']),('input',trial['payload']),('output',raw))})
    (out/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print(out.name,counts,'I2C errors',sum(bool(r['error']) for r in reads),manifest['hashes']['output'][:12],flush=True)
    return manifest


def replay(build,folder):
    """Cold audit of a saved run. Never trust a cached summary or a stale flight."""
    manifest = json.loads((folder/'manifest.json').read_text())
    case = Case(**manifest['case'])
    trial = prepare(build,case)
    raw = (folder/'rig.log').read_bytes()
    check(trial['payload']==(folder/'stimulus.txt').read_bytes() and
          trial['world']==(folder/'private.csv').read_bytes(),'Recording changed')
    reads,counts = verify(build,trial,raw)
    expected = dict(case=asdict(case),schedule=schedule(case),counts=list(counts),reads=reads,
                    hashes={k:sha256(v).hexdigest() for k,v in (
                        ('world',trial['world']),('input',trial['payload']),('output',raw))})
    check(manifest==expected,'Invalid manifest')
    return trial,split(raw)


def differences(a,b):
    from itertools import zip_longest
    def first(x,y):
        for i,(l,r) in enumerate(zip_longest(x,y)):
            if l!=r:
                return i
        return None
    def bus_events(log):
        for reply in log:
            for event in reply.split(' ',2)[2].rstrip(';').split(';'):
                ps,key,v = event.split(',')
                yield int(ps)//1000,key,int(v)
    def time_diff(x,y):
        for l,r in zip_longest(x,y):
            if l!=r:
                return min(v[0] for v in (l,r) if v is not None)
    (left,(spi,bus,pins)),(right,(other,slow,edges)) = a,b
    index = first(left['rows'],right['rows'])
    return dict(world_tick=index+1 if index is not None else None,
                discrete_ns=time_diff(pins,edges),spi_ns=time_diff(bus_events(spi),bus_events(other)),
                i2c_ns=time_diff(bus,slow))


def excerpt(folder):
    """Curate actual pin and bus events. All events are checked before archiving."""
    spi,slow,edges = split((folder/'rig.log').read_bytes())
    manifest = json.loads((folder/'manifest.json').read_text())
    return dict(hashes=manifest['hashes'],spi_hash=sha256('\n'.join(spi).encode()).hexdigest(),
                pins_hash=sha256(encode(edges)).hexdigest(),
                spi={str(t):spi[t-1] for t in (1,2,202,203,207,400,401,402,2000)},
                pins=[list(e) for e in edges if e[1]>=2 and 998000000<=e[0]<=1020000000],
                bus=[r for r in slow if r[1] not in NAMES])


def audit_excerpt(build,case,data):
    trial = prepare(build,case)
    for k,key in [('input','payload'),('world','world')]:
        check(sha256(trial[key]).hexdigest()==data['hashes'][k],'Flight or conversion changed')
    check(sha256(encode(trial['edges'])).hexdigest()==data['pins_hash'],'Pin history changed')
    check([list(e) for e in trial['edges'] if e[1]>=2 and 998000000<=e[0]<=1020000000]==data['pins'],
          'Incorrect PWM excerpt')
    audit_lines(build,trial,trial['edges'])
    readings = {}
    check(list(map(int,data['spi']))==[1,2,202,203,207,400,401,402,2000],'Wrong SPI selection')
    for key,reply in data['spi'].items():
        t = int(key)
        imu = trial['imu']
        readings[key] = imu_stream.verify(reply,t,COUNT,imu.get(t*STEP),imu.get((t-1)*STEP))
    slow = sorted(data['bus']+trial['slow'],key=lambda x:x[0])
    reads = pressure.audit(case.bus,slow,trial['slow'],True,pressure.ORIGIN)
    rows = trial['rows']
    return dict(gyro={k:v[1] for k,v in readings.items()},
                travel=[[r['left_norm']*18,r['right_norm']*18] for r in rows[199:211]],
                errors=[i for i,r in enumerate(reads,1) if r['error']],
                compass=[r['rx'] for r in reads if r['address']==pressure.COMPASS],
                roll=[r['bank_rad'] for r in rows[::10]],
                spi=data['spi']['207'],pins=data['pins'],hashes=data['hashes'])


CASES = dict(clean=Case(),lost=Case(right='lost'),held=Case(bus='held'),both=Case(right='lost',bus='held'))


def report(build,archive):
    traces = {}
    for key,case in CASES.items():
        data = json.loads((archive/(key+'.json')).read_text())
        traces[key] = audit_excerpt(build,case,data)
    for a,b in [('clean','held'),('lost','both')]:
        first,second = [json.loads((archive/(k+'.json')).read_text()) for k in (a,b)]
        check(all(first[k]==second[k] for k in ['spi_hash','pins_hash']) and
              first['hashes']['world']==second['hashes']['world'],'I2C affected independent paths')
    return Path(__file__).with_suffix('.html').read_text().replace('/*DATA*/',json.dumps(traces,separators=(',',':')))


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build',type=Path,default=ROOT/'build/cloud-board')
    parser.add_argument('--lab-build',type=Path,default=ROOT/'build/zedboard')
    parser.add_argument('--output',type=Path)
    parser.add_argument('--replay',type=Path,help='Re-audit the saved rig folder and optionally branch it')
    parser.add_argument('--right',choices=(*harness.MODES,'timeout','reenable'))
    parser.add_argument('--bus',choices=pressure.MODES)
    parser.add_argument('--gnss-fault',choices=('clean','missing','short'))
    parser.add_argument('--seed',type=int)
    for field,v in asdict(Case()).items():
        if isinstance(v,bool):
            parser.add_argument('--'+field.replace('_','-'),action=argparse.BooleanOptionalAction)
    args = parser.parse_args()
    base = replay(args.build,args.replay) if args.replay else None
    cfg = asdict(base[0]['case'] if base else Case())
    settings = {k:v for k,v in vars(args).items() if k in cfg and v is not None}
    if not args.output and (settings or not base):
        parser.error('Recording or branching requires a fresh --output directory')
    if base:
        print('Verified',args.replay)
    if args.output:
        live(args.build,args.lab_build,args.output,Case(**(cfg|settings)))
        if base:
            diff = differences(base,replay(args.build,args.output))
            print('First differences',json.dumps(diff))
            (args.output/'differences.json').write_text(json.dumps(diff,indent=2)+'\n')
