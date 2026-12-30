#!/usr/bin/env python3
"""Exercise and audit the Tern world-side SPI device through the pinned lab's RTL."""
import argparse
import csv
from hashlib import sha256
import io
import json
from pathlib import Path
import struct
import subprocess

from avionics import ROOT, Trace, capture, crossing

EDGE = 5_010_000_000  # ps in SystemC, 1.035 s in the Tern recording
MODES = ('before','during','at','after','missed')
EVENTS = {'select','sample','rx_request','rx_response','returned','drdy','boundary','ready_after'}


def check(condition, why):
    if not condition:
        raise ValueError(why)


def conversions(exe):
    _,rows = capture(exe)
    a,b = crossing(Trace(rows))
    check((a.tick,b.tick)==(205,206) and b.ready_ns-a.ready_ns==5_000_000,'Unexpected crossing')
    return a.codes,b.codes


def parse(raw):
    rows = csv.reader(io.StringIO(raw.decode('ascii')))
    check(next(rows,None)==['ps','event','value'],'Missing SystemC header')
    return [[int(t),kind,int(v)] for t,kind,v in rows]


def audit(events, mode, codes):
    """Reconstruct bytes from pin samples independently of the AXI results."""
    old,new = [struct.pack('>6h',*sample) for sample in codes]
    expected = {
        'before': ((3,old),(3,new)),
        'during': ((3,old),(7,new)),
        'at': ((7,new),(1,new)),
        'after': ((7,new),(1,new)),
        'missed': ((3,old),(1,old)),
    }[mode]
    first = {'before':-6980,'during':-1980,'at':0,'after':1020,'missed':-1980}[mode]
    starts = [EDGE+first*1000,EDGE+10_020_000]
    frame = -1
    selected = False
    last = -1
    pins,rx,ready,finished,holds,words = [],[],[],[],[],[]
    pending = None
    for t,kind,v in events:
        check(t>=last and t>=0 and kind in EVENTS,'Unordered or unknown event')
        last = t
        if kind=='drdy':
            ready.append((t,v))
        elif kind=='boundary':
            holds.append((t,v))
            check(v==int(selected),'Selection mismatch at hold')
        elif kind=='ready_after':
            check(not selected and frame==len(finished),'Misplaced ready check')
            finished.append(v)
        elif kind=='select':
            check(v in (0,1) and v!=selected,'Unpaired chip select')
            selected = bool(v)
            if selected:
                frame += 1
                check(frame<2 and t==starts[frame],'Wrong selection phase')
                pins,rx = [],[]
            else:
                check(len(pins)==104 and len(rx)==13 and pending is None,'Short burst')
                flag,axes = expected[frame]
                check(bytes(rx)==bytes([flag])+axes,'Wrong status or torn conversion')
                words.append(bytes(rx).hex())
        else:
            check(selected and 0<=frame<2,'Event outside select')
            if kind=='sample':
                check(pending is None and 0<=v<=3 and len(pins)<8*(len(rx)+1),'Bad sample')
                check(v>>1==int(not pins),'Unexpected command or dummy bit')
                dt = 40_000 if len(pins)%8 else 140_000
                check(t==(pins[-1][0]+dt if pins else starts[frame]+80_000),'Clock edge moved')
                pins.append((t,v&1))
            elif kind=='rx_request':
                check(v==12 and pending is None and len(pins)==8*(len(rx)+1)
                      and t>pins[-1][0],'Missing bits before SPI_RX')
                pending = ('request',t)
            elif kind=='rx_response':
                check(pending and pending[0]=='request' and t>pending[1],'Unpaired AXI response')
                byte = sum(bit<<(7-i) for i,(_,bit) in enumerate(pins[-8:]))
                check(v==byte,'MISO and AXI disagree')
                pending = ('response',t,v)
            else:
                check(pending==('response',t,v),'Host word differs from AXI')
                rx.append(v)
                pending = None
    check(frame==1 and not selected and len(words)==2,'Incomplete capture')
    check(holds==[(EDGE,int(mode in ('during','missed')))],'Missing or extra hold')
    check(finished==[int(mode=='during'),0],'Wrong ready level after read')
    drops = [t for t,k,v in events if k=='select' and v==0]
    levels = [(0,0),(10_000_000,1)]
    if mode!='during':
        levels.append((drops[0],0))
    if mode=='before':
        levels.append((EDGE,1))
    if mode in ('before','during'):
        levels.append((drops[1],0))
    check(ready==levels,'Data-ready transition mismatch')
    return words


def execute(command, mode, codes, out):
    # The only data admitted to the separate SystemC process are six signed
    # codes per conversion. Withholding a conversion omits the row entirely.
    payload = ''.join(' '.join(map(str,row))+'\n' for row in codes[:1 if mode=='missed' else 2])
    raw = []
    for trial in range(2):
        result = subprocess.run([*command,mode],input=payload.encode('ascii'),capture_output=True,timeout=30)
        if out:
            (out/f'{mode}-{trial}.csv').write_bytes(result.stdout)
            (out/f'{mode}-{trial}.stderr').write_bytes(result.stderr)
        check(result.returncode==0,result.stderr.decode(errors='replace'))
        raw.append(result.stdout)
    check(raw[0]==raw[1],f'{mode} differs across fresh processes')
    events = parse(raw[0])
    words = audit(events,mode,codes)
    print(mode, *words)
    return dict(events=events,sha256=sha256(raw[0]).hexdigest())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build',type=Path,default=ROOT/'build/cloud-board')
    parser.add_argument('--lab-build',type=Path,default=ROOT/'build/zedboard')
    parser.add_argument('--output',type=Path,help='Fresh directory for raw captures and replay')
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
    codes = conversions(args.build/'dynamics/tern-bench')
    command = [args.build/'board/imu-bench',args.lab_build/'vzlab_spi_native.so',
               args.build/'board/libtern-imu.so']
    runs = {mode:execute(command,mode,codes,args.output) for mode in MODES}
    if args.output:
        data = json.dumps(dict(edge=EDGE,codes=codes,runs=runs),separators=(',',':'))
        template = Path(__file__).with_suffix('.html').read_text()
        (args.output/'imu.html').write_text(template.replace('/*DATA*/',data))
        print(args.output/'imu.html')


if __name__ == '__main__':
    main()
