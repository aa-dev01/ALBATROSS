"""Render a short window of a pilot tape after exact native replay and review."""
import json
import math
from pathlib import Path
import re
import struct
import subprocess
import sys


def number(token):
    return struct.unpack('>d',int(token,16).to_bytes(8,'big'))[0]


def report(exe,tape):
    review = subprocess.check_output([exe,'--review-level1',tape],text=True,timeout=60)
    match = re.fullmatch(r'INELIGIBLE  pilot recording  12000 samples\n'
                         r'Initial ASL \(m\)  ([\d.]+)\n'
                         r'First issue at tick (\d+)  heading error \(deg\)  ([-\d.]+)\n',review)
    if not match:
        raise ValueError('Expected the neutral heading experiment')
    datum,first,error = match.groups()
    tick = int(first)
    window = []
    header,*rows,end = Path(tape).read_text().splitlines()
    if not header.startswith('ALBATROSS-3 ') or end!='END 12000' or not 100<tick<=11900:
        raise ValueError('Unavailable Tern window')
    for i,line in enumerate(rows,1):
        f = line.split()
        if f[:6]!=[str(i),'0','0','0','0','3fd3333333333333']:
            raise ValueError('Expected fixed pilot and no faults')
        if abs(i-tick)<=100:
            asl,agl,bank,pitch,yaw,tas = map(number,f[12:18])
            values = [math.degrees(yaw),asl-float(datum),math.degrees(bank),math.degrees(pitch),tas]
            window.append([round(v,6) for v in values])
    if abs(window[100][0]-270-float(error))>1e-6 or not window[100][0]<265<=window[99][0]:
        raise ValueError('Heading excerpt disagrees with observer')
    data = dict(first=tick,seed=int(header.split()[3]),rows=window)
    template = Path(__file__).with_suffix('.html').read_text()
    return template.replace('/*DATA*/',json.dumps(data,separators=(',',':'),allow_nan=False))


if __name__=='__main__':
    print(report(*sys.argv[1:]),end='')
