"""Loss of one output while airborne. Re-enable is a separate host test event."""
import csv
import io
from pathlib import Path
import subprocess
import sys

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from harness import stimulus
from rig import pwm
from signal_tape import check, encode

exe = Path(sys.argv[1])


def flight(loss=0,enable=None,cold=False):
    admitted = [p for p in stimulus(0)
                if not (p[0]=='right' and 1000000<=p[2]<1000000+loss*20000)]
    lines = [(ns//1000,pin-2,v) for ns,pin,v in pwm(admitted)]
    if enable is not None:
        lines.append((enable,5,1))
    raw = subprocess.check_output([exe,'reset' if cold else 'edges','--sources'],
                                  input=encode(sorted(lines)),timeout=15)
    return list(csv.DictReader(io.StringIO(raw.decode())))


cold = flight(cold=True)
check(all(float(r['shaft_w'])==0 for r in cold),'Motor on at reset')
one = flight(1)
two = flight(2)
restart = flight(2,1080000)
check(len(one)==len(two)==len(restart)==len(cold)==2000,'Truncated airborne test')
check(one[:204]==two[:204] and two[:216]==restart[:216],'Early divergence')
check(float(one[205]['shaft_w'])==270,'Single omission cut power')
check(float(two[204]['shaft_w'])==270 and all(float(r['shaft_w'])==0 for r in two[205:]),
      'Trip timing or unintended re-enable')
check(float(two[205]['left_norm'])<float(two[204]['left_norm']),'Did not centre')
check(float(two[208]['right_norm'])>0 and float(two[208]['shaft_w'])==0,'No surface recovery')
check(float(restart[216]['shaft_w'])==5.625,'ESC restart bypassed slew')

# A malformed event stream cannot be treated as silence or a pilot command.
for malformed in (b'-1 0 0\n',b'10000000 0 0\n',b'0 6 1\n',b'0 5 2\n',b'0 0 0 extra\n',
                  b'1 1 1\n0 0 0\n',b'0 1 1\n0 1 0\n',b'0 5 1\n0 3 0\n'):
    result = subprocess.run([exe,'edges','--sources'],input=malformed,capture_output=True,timeout=10)
    check(result.returncode!=0 and not result.stdout,'Accepted malformed output stream')
