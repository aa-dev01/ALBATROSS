"""Measure the 5 ms bench's energy error for an abrupt simulated loss at 270 W."""
import argparse
import csv
from hashlib import sha256
import io
from pathlib import Path
import subprocess

from signal_tape import check, encode

DEFAULT = Path(__file__).resolve().parents[1]/'build/cloud/dynamics/tern-bench'
PHASES = (0,1,1250,2500,3750,4999,5000)


def measure(exe,phase):
    check(0<=phase<=5000,'Phase must be between 0 and 5000 us')
    # Identical airborne widths, but no second or third right aileron pulse.
    # No enable follows the loss. All five wires return by 80 ms + phase.
    events = []
    for channel,width in enumerate((1500,1500,1500,1500,1300)):
        for t in range(20000+phase,10000000,20000):
            if channel==2 and 40000<=t<80000:
                continue
            events.extend([(t-width,channel,1),(t,channel,0)])
    raw = subprocess.check_output([exe,'edges','--sources'],input=encode(sorted(events)),timeout=30)
    rows = list(csv.DictReader(io.StringIO(raw.decode('ascii'))))
    check(len(rows)==2000 and all(int(r['tick'])==i for i,r in enumerate(rows,1)),
          'Missing or out-of-order steps')
    watts = [float(r['shaft_w']) for r in rows]
    steps = 13+phase//5000
    check(watts==[270]*steps+[0]*(2000-steps),'Review power sampling or interlock behavior')
    end = 20000+phase+45000
    # Compare an instantaneous cut at the contractual timeout with the
    # constant shaft input used throughout each 5 ms dynamics step.
    ideal = 270*end/1e6
    sampled = sum(watts)*5000/1e6
    return end,ideal,sampled,sha256(raw).hexdigest()


def sweep(exe,phases):
    print('Expiry (us)    Ideal (J)    Bench (J)    Omitted (J)')
    hashes = {}
    for phase in phases:
        end,ideal,sampled,digest = measure(exe,phase)
        hashes.setdefault(end//5000,digest)
        check(hashes[end//5000]==digest,'Review divergent 200 Hz histories')
        print(f'{end:11} {ideal:12.5f} {sampled:12.5f} {ideal-sampled:14.5f}')
    check(len(set(hashes.values()))==len(hashes),'Missing change at next step')
    for count,digest in sorted(hashes.items()):
        print(f'{count} powered steps · 2000-row CSV  {digest}')


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--exe',type=Path,default=DEFAULT)
    parser.add_argument('--phase-us',type=int,nargs='+',default=PHASES)
    args = parser.parse_args()
    sweep(args.exe,args.phase_us)
