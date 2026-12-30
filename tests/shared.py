"""Audit all four devices against fresh conversion codes and the retained flight."""
from copy import deepcopy
from pathlib import Path
import sys
import tempfile

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from pressure import ROOT, audit, campaign, check, sources, verify

build = Path(sys.argv[1])
exe = build/'dynamics/tern-bench'
reference = verify(exe,ROOT/'docs/evidence/shared.html',True)
if len(sys.argv)==3:
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)/'live'
        campaign(build,Path(sys.argv[2]),out,True)
        check(verify(exe,out/'shared.html',True)==reference,'Live four-device traces changed')

for mode,trial in reference.items():
    reads = trial['reads']
    failed = [i+1 for i,r in enumerate(reads) if r['error']]
    check(failed=={'held':list(range(7,14)),'silent':[7]}.get(mode,[]),'Unexpected failed requests')
    check(all(not r['rx'] for r in reads if r['error']),'Fabricated response')
    check([r['rx'] for r in reads[13:]]==[r['rx'] for r in reference['clean']['reads'][13:]],
          'Recovery changed the data or timing')

trial = reference['clean']
reads = trial['reads']
def payload(i):
    return bytes(b for _,b in reads[i-1]['rx'])
check(payload(11)==payload(5)==bytes.fromhex('01 00 D8 06 88 12 27'),'Mixed magnetic axes')
check(payload(15)==bytes.fromhex('01 00 DC 06 85 12 28'),'Missing compass update')
check(payload(6)==payload(13)==payload(16)==bytes.fromhex('01 56 B8 05 CD'),'Unexpected battery payload')
check(sum(t>12000000 for t,_ in reads[10]['rx'])==3,'Wrong update phase')
for key in ('battery','compass','axi','wire'):
    rows = deepcopy(trial['events'])
    next(r for r in rows if r[0]>=12000000 and r[1]==key)[2] ^= 1
    try:
        audit('clean',rows,sources(exe),True)
    except ValueError:
        continue
    raise ValueError('Accepted changed '+key)
print('Four-device bus, atomic conversions, shared fault and recovery verified')
