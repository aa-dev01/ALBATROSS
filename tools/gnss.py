#!/usr/bin/env python3
"""World-side GNSS UART source and offline logic analyser. No aircraft receiver."""
import argparse
from binascii import crc_hqx
import json
from pathlib import Path
import struct

from avionics import ROOT, STEP, Trace, capture
from signal_tape import END, check, observe

BAUD = 115200
SYNC = b'\xa5\x5a'
PAYLOAD = struct.Struct('>Biiihhh')
FAULT_SLOT = 5
PHASE = 3_000_000


def elapsed(bits):
    # Round each absolute bit boundary once, without accumulating period error.
    return (bits*10**9+BAUD//2)//BAUD


def message(codes,valid=True):
    body = bytes([PAYLOAD.size])+PAYLOAD.pack(int(valid),*(codes if valid else (0,)*6))
    return SYNC+body+crc_hqx(body,0xffff).to_bytes(2,'big')


def transmit(start,frame):
    level = 1
    for i,byte in enumerate(frame):
        word = (byte<<1) | 512
        for bit in range(10):
            new = (word>>bit)&1
            if new!=level:
                yield start+elapsed(i*10+bit),0,new
                level = new


def serial(samples,delay=PHASE,no_fix=False,fault='clean'):
    check(fault in ('clean','missing','short') and delay in (0,PHASE),'Unknown setting')
    events = []
    for slot,s in enumerate(samples,1):
        if s.ready_ns>=END:
            break
        check(not any(s.clipped),'Out of range GNSS fix')
        if slot==FAULT_SLOT and fault=='missing':
            continue
        frame = message(s.codes,not (no_fix and slot==1))
        if slot==FAULT_SLOT and fault=='short':
            frame = frame[:-1]
        start = s.ready_ns+delay
        check(start+elapsed(10*len(frame))<=END,'Incomplete recording')
        events.extend(transmit(start,frame))
    return events


def analyse(events):
    """Group by idle gaps and sample cell centres independently of source labels."""
    groups = []
    for ns,pin,level in events:
        check(pin==0,'Unexpected pin')
        if not groups or ns-groups[-1][-1][0]>1_000_000:
            groups.append([])
        groups[-1].append((ns,level))
    for group in groups:
        start = group[0][0]
        # Last transition is into the final stop bit or an earlier high data bit.
        size = 1+((group[-1][0]-start)*BAUD)//10**10
        level,index = 1,0
        data = bytearray()
        for byte in range(size):
            word = 0
            for bit in range(10):
                n = byte*10+bit
                centre = start+(2*n+1)*10**9//(2*BAUD)
                if index<len(group) and group[index][0]<=centre:
                    ns,new = group[index]
                    check(new==1-level and abs((ns-start)*BAUD-n*10**9)<=BAUD//2,'Bad edge')
                    level = new
                    index += 1
                word |= level<<bit
            check(word&513==512,'Bad UART framing')
            data.append((word>>1)&255)
        check(index==len(group) and data[:3]==SYNC+bytes([19]),'Malformed burst')
        check(len(data) in (23,24),'Unexpected burst length')
        if len(data)==24:
            check(crc_hqx(data[2:-2],0xffff)==int.from_bytes(data[-2:],'big'),'Bad CRC')
        yield start,bytes(data)


def audit(samples,events,delay,no_fix,fault):
    bursts = iter(analyse(events))
    rows = []
    for slot,s in enumerate(samples,1):
        if s.ready_ns>=END:
            break
        start = s.ready_ns+delay
        raw = b''
        if not (slot==FAULT_SLOT and fault=='missing'):
            when,raw = next(bursts,(None,None))
            check(when==start,'Missing or late GNSS burst')
            valid = not (slot==1 and no_fix)
            expected = message(s.codes,valid)
            length = 23 if slot==FAULT_SLOT and fault=='short' else 24
            check(raw==expected[:length],'Wrong fix, validity or truncation')
        rows.append(dict(acquired=s.tick*STEP,ready=s.ready_ns,start=start if raw else None,
                         stop=start+elapsed(10*len(raw)) if raw else None,wire=raw.hex()))
    check(next(bursts,None) is None,'Extra GNSS burst')
    return rows


def campaign(build,live=False,out=None):
    if out:
        out.mkdir(parents=True)
    _,rows = capture(build/'dynamics/tern-bench')
    samples = Trace(rows).samples['GNSS']
    bench = build/'board/signal-bench' if live else None
    traces = {}
    for delay in (0,PHASE):
        for no_fix in (False,True):
            for fault in ('clean','missing','short'):
                key = f'{delay}-{int(no_fix)}-{fault}'
                args = delay,no_fix,fault
                tape = serial(samples,*args)
                observed,digest = observe(tape,bench,out/key if out else None)
                records = audit(samples,observed,*args)
                check(len(records)==49,'Wrong conversion count')
                traces[key] = dict(sha=digest,edges=len(tape),records=records)
    html = Path(__file__).with_suffix('.html').read_text().replace('/*DATA*/',json.dumps(traces,separators=(',',':')))
    if out:
        (out/'gnss.html').write_text(html)
    return html


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build',type=Path,default=ROOT/'build/cloud')
    parser.add_argument('--systemc',action='store_true')
    parser.add_argument('--output',type=Path,required=True)
    args = parser.parse_args()
    campaign(args.build,args.systemc,args.output)
    print('12 traces verified',args.output/'gnss.html')
