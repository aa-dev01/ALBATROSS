#!/usr/bin/env python3
"""Replay measured traffic from two Tern pressure devices on the stock I2C controller."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import subprocess

from avionics import ROOT, Trace, capture

PITOT, STATIC = 0x28, 0x76
MODES = ('clean','silent','stretch','held')
# Controller request times in us relative to 1.998 s of the source recording.
READS = ((10,PITOT),(210,STATIC),(560,STATIC),(800,PITOT),(1880,PITOT),(2100,STATIC),
         (12100,STATIC),(13000,STATIC),(13400,PITOT),(22100,PITOT),(31857,STATIC),(32100,STATIC))
COMPASS, BATTERY = 0x1e, 0x40
FIELDS = {PITOT:('pitot',2),STATIC:('static',3),COMPASS:('compass',6),BATTERY:('battery',4)}
SHARED = ((10,PITOT),(210,STATIC),(420,COMPASS),(680,BATTERY),(1000,COMPASS),(1300,BATTERY),
          (1880,PITOT),(2100,STATIC),(2300,COMPASS),(2600,BATTERY),(11830,COMPASS),
          (12100,STATIC),(12300,BATTERY),(13000,STATIC),(13200,COMPASS),(13500,BATTERY),(13750,PITOT))
ORIGIN = 1_998_000_000  # ns
HEADER = 'ps,event,value'
TEMPLATE = Path(__file__).with_suffix('.html')


def check(ok,why):
    if not ok:
        raise ValueError(why)


def sources(exe,shared=False):
    _,rows = capture(exe)
    sensors = Trace(rows)
    events = []
    if shared:
        # Keep the shaft channel off I2C. Pack only the two battery fields.
        for us,name in [(900,'Pitot'),(900,'Barometer'),(900,'Compass'),(900,'Power'),
                        (2000,'Pitot'),(12000,'Barometer'),(12000,'Compass'),(12000,'Power')]:
            sample = sensors.latest(name,ORIGIN+us*1000)
            n = {'Compass':3,'Power':2}.get(name,1)
            check(sample and not any(sample.clipped[:n]),'Missing or clipped conversion')
            check(us==900 or sample.ready_ns==ORIGIN+us*1000,'Unexpected publication')
            code = sample.codes[0]
            if n>1:
                code = int.from_bytes(b''.join((v&65535).to_bytes(2,'big') for v in sample.codes[:n]),'big')
            key = {'Power':'battery','Barometer':'static'}.get(name,name.lower())
            events.append([us*1000,key,code])
        return events
    for ns,name in [(500000,'Pitot'),(500000,'Barometer'),(2000000,'Pitot'),
                    (12000000,'Barometer'),(22000000,'Pitot'),(32000000,'Barometer')]:
        sample = sensors.latest(name,ORIGIN+ns)
        check(sample and not any(sample.clipped),'Missing or clipped pressure sample')
        if ns!=500000:
            check(sample.ready_ns==ORIGIN+ns,'Conversion schedule changed')
        events.append([ns,'pitot' if name=='Pitot' else 'static',sample.codes[0]])
    return events


def parse(raw):
    header,*body = raw.decode('ascii').splitlines()
    check(header==HEADER and raw.endswith(b'\n'),'Invalid CSV')
    rows = []
    for line in body:
        ps,key,value = line.split(',')
        ns,remainder = divmod(int(ps),1000)
        check(not remainder and (not rows or ns>=rows[-1][0]),'Off-grid or unordered event')
        rows.append([ns,key,int(value)])
    check(encode(rows)==raw,'Non-canonical capture')
    return rows


def encode(rows):
    return (HEADER+'\n'+''.join(f'{ns*1000},{key},{value}\n' for ns,key,value in rows)).encode('ascii')


def check_byte(edges,byte,ack,stretch,nack):
    """Reconstruct SDA on all nine rising edges, including the receiver's response."""
    clocks = []
    for when,old,new in edges:
        if (old^new)&2:
            check((old^new)==2,'SDA changed at a clock edge')
            clocks.append((when,new))
        else:
            check(old<2 and new<2 and old!=new,'Unexpected START/STOP or repeated edge')
    if nack:
        # The controller releases SCL immediately after the failed address.
        check(clocks and clocks.pop()==(22520,3),'Missing NACK release')
    check(len(clocks)==18,'Wrong clock count')
    bits = 0
    for bit in range(9):
        rise,fall = clocks[bit*2:bit*2+2]
        t = 1260+2500*bit+(13630 if stretch else 0)
        check(rise[0]==t and rise[1]>=2 and fall==(t+1250,rise[1]-2),'Invalid SCL timing')
        bits = 2*bits+(rise[1]&1)
    check(bits==byte*2+int(not ack),f'Wrong serial byte or ACK for {byte:#04x}')


def audit(mode,rows,conversions,shared=False,origin=0):
    """Independently check the recorded pin transitions, AXI responses and source words."""
    check(mode in MODES,'Unknown mode')
    keys = {key for _,key,_ in conversions}
    check([r for r in rows if r[1] in keys]==conversions,'Wrong conversion history')
    events = iter(r for r in rows if r[1] not in keys)
    result = []
    count,wire = 0,3

    def expect(ns,key,value):
        observed = next(events,None)
        check(observed==[ns,key,value],f'Expected {ns} {key} {value}, got {observed}')

    for us,address in (SHARED if shared else READS):
        start = ns = us*1000 + (origin if us>=1000 else 0)
        expect(start,'read',address)
        name,width = FIELDS[address]
        prior = [code for at,key,code in conversions if at<=start and key==name]
        word = prior[-1] if prior else 0
        frame = [int(bool(prior)),*word.to_bytes(width,'big')]
        commands = [(1,0),(3,address*2),(3,0),(1,0),(3,address*2+1)]
        commands += [(4,b) for b in frame[:-1]]+[(5,frame[-1]),(2,0)]
        blocked = mode=='held' and 1880<us<=12300
        check(wire==(1 if blocked else 3),'Unexpected line state before request')
        returned = []
        for j,(op,byte) in enumerate(commands):
            if op==3:
                ns += 30  # TX register write before the controller command
            expect(ns,'op',op)
            nack = mode=='silent' and us==1880 and j==1
            hold = mode=='held' and us==1880 and j==2
            stretch = mode=='stretch' and us==1880 and j==2
            error = 1 if nack else 3 if blocked or hold else 0
            edges = []
            event = next(events,None)
            while event and event[1]=='wire':
                when,_,value = event
                check(0<=value<=3 and value!=wire and when>=ns,'Invalid line transition')
                edges.append((when-ns,wire,value))
                wire = value
                event = next(events,None)
            if blocked or hold:
                check(edges==([(30,1,0),(40980,0,1)] if hold else []),'Clock was not held low')
                duration = 41010
            elif op==1:
                if j==0:
                    check(edges==[(1270,3,2),(2510,2,0)],'Bad START')
                    duration = 2550
                else:
                    check(edges==[(1260,1,3),(2510,3,2),(3750,2,0)],'Bad repeated START')
                    duration = 3790
            elif op==2:
                check(edges==[(30,1,0),(1260,0,2),(2510,2,3)],'Bad STOP')
                duration = 3770
            else:
                check_byte(edges,byte,op!=5 and not nack,stretch,nack)
                duration = 36170 if stretch else 22550
                count += int(not nack)
            ns += duration
            status = 4 if error else 2 if op==2 else 18
            check(event==[ns,'status',status],f'Wrong terminal status at {ns}')
            expect(ns+20,'error',error)
            ns += 40
            expect(ns,'count',count)
            if error:
                break
            if op in (4,5):
                ns += 20
                expect(ns,'axi',byte)
                expect(ns,'rx',byte)
                returned.append([ns,byte])
        expect(ns,'end',error)
        result.append(dict(start=start,end=ns,address=address,error=error,count=count,rx=returned))
        if mode=='held' and us==(12300 if shared else 12100):
            # Release occurs outside a request, 10.7 ms after the address ACK.
            expect(origin+12_605_130,'wire',3)
            wire = 3
    check(next(events,None) is None and wire==3,'Trailing events or unfinished transaction')
    return result


def campaign(build,lab,out,shared=False):
    conversions = sources(build/'dynamics/tern-bench',shared)
    payload = (' '.join(str(r[2]) for r in conversions)+'\n').encode('ascii')
    out.mkdir(parents=True)
    data = {}
    for mode in MODES:
        cmd = [build/'board/pressure-bench',lab/'vzlab_i2c_native.so',
               build/'board/libtern-pressure.so',('shared-' if shared else '')+mode]
        for trial in ('a','b'):
            dest = out/(mode+'-'+trial)
            with dest.with_suffix('.csv').open('xb') as log,dest.with_suffix('.stderr').open('xb') as err:
                subprocess.run(cmd,input=payload,stdout=log,stderr=err,check=True,timeout=60)
            raw = dest.with_suffix('.csv').read_bytes()
            rows = parse(raw)
            reads = audit(mode,rows,conversions,shared)
            if trial=='a':
                first = raw
            else:
                check(first==raw,'Changed on repeat')
        data[mode] = dict(events=rows,reads=reads,sha=sha256(raw).hexdigest())
        print(mode,len(rows),'events,',reads[-1]['count'],'bytes,',data[mode]['sha'][:12],flush=True)
    (out/('shared.html' if shared else 'pressure.html')).write_text(render(data,shared))


def render(data,shared=False):
    template = TEMPLATE.with_name('shared.html') if shared else TEMPLATE
    return template.read_text().replace('/*DATA*/',json.dumps(data,separators=(',',':')))


def verify(exe,report,shared=False):
    html = report.read_text()
    data = json.JSONDecoder().raw_decode(html.split('const data=',1)[1])[0]
    check(tuple(data)==MODES and render(data,shared)==html,'Changed report or missing mode')
    conversions = sources(exe,shared)
    for name,run in data.items():
        raw = encode(run['events'])
        check(sha256(raw).hexdigest()==run['sha'],'Capture hash mismatch')
        check(audit(name,parse(raw),conversions,shared)==run['reads'],'Report diverged from events')
    return data


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build',type=Path,default=ROOT/'build/cloud-board')
    parser.add_argument('--lab-build',type=Path,default=ROOT/'build/zedboard')
    dest = parser.add_mutually_exclusive_group(required=True)
    dest.add_argument('--output',type=Path)
    dest.add_argument('--verify',type=Path)
    parser.add_argument('--shared',action='store_true',help='Use all four I2C devices')
    args = parser.parse_args()
    if args.output:
        campaign(args.build,args.lab_build,args.output,args.shared)
    verify(args.build/'dynamics/tern-bench',args.verify or args.output/('shared.html' if args.shared else 'pressure.html'),args.shared)
    print('All four traces verified')
