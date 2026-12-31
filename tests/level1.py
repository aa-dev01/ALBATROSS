"""A full, repeatable pilot flight, never admissible as a board run."""
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tools'))
from first_breath import report

exe = Path(sys.argv[1])


def check(ok,why):
    if not ok:
        raise ValueError(why)


def run(*args,ok=True):
    result = subprocess.run([exe,*args],capture_output=True,timeout=60,text=True)
    check((result.returncode==0)==ok,result.stderr or str(args))
    return result.stdout


with tempfile.TemporaryDirectory() as work:
    path,repeat = (Path(work)/name for name in ('control.alb','repeat.alb'))
    for tape in (path,repeat):
        run('--record-tern-neutral',tape)
    check(path.read_bytes()==repeat.read_bytes(),'Control history changed')
    review = run('--review-level1',path)
    check('INELIGIBLE  pilot recording  12000 samples' in review and
          'First issue at tick 806  heading error (deg)' in review,review)
    check(report(exe,path)==(root/'docs/evidence/first-breath.html').read_text(),
          'Archived window changed')
    lines = path.read_text().splitlines()
    check(len(lines)==12002 and lines[-1]=='END 12000','Incomplete tape')
    for tick,line in enumerate(lines[1:-1],1):
        fields = line.split()
        check(fields[:6]==[str(tick),'0','0','0','0','3fd3333333333333'],'Changed pilot')
        if tick in (805,806):
            radians = struct.unpack('>d',int(fields[16],16).to_bytes(8,'big'))[0]
            check((math.degrees(radians)<265)==(tick==806),'Wrong side of heading limit')
    changed = lines[806].split()
    changed[16]='0'
    lines[806]=' '.join(changed)
    path.write_text('\n'.join(lines)+'\n')
    run('--review-level1',path,ok=False)
    run('--review-level1',Path(work)/'missing.alb',ok=False)
