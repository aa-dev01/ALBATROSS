"""Rebuild the offline audit from exact pilot replays and the pinned study summary."""
import json
from math import degrees
from pathlib import Path
import subprocess
import sys
import tempfile

from propeller import audit, require
from prop_study import ARCHIVE


def report(cases):
    study = json.loads(ARCHIVE.read_text())
    for name,rows in cases.items():
        ref = study['flights'][name]
        require(len(rows)==ref['samples'] and
                sum(r['outside_table'] for r in rows)==ref['outside_jsbsim'], 'Changed coverage')
    pair = list(zip(cases['front'],cases['front-control'],strict=True))
    peak = max(range(len(pair)),key=lambda i:abs(pair[i][0]['bank_rad']-pair[i][1]['bank_rad']))
    timeout = cases['timeout']
    limit = next(i for i,r in enumerate(timeout) if r['outside_table'])
    require(limit>60 and peak>60,'Incomplete history')
    gust = [[round(degrees(a['bank_rad']),5),round(degrees(b['bank_rad']),5)]
            for a,b in pair[peak-60:peak+61]]
    cut = [[round(r['advance_ratio'],7),round(r['eval_rpm'],2),int(r['outside_table'])]
           for r in timeout[limit-60:limit+61]]
    require(len(gust)==len(cut)==121,'Incomplete window')
    data = dict(start=study['initial'],peak=peak+1,limit=limit+1,gust=gust,cut=cut)
    return Path(__file__).with_suffix('.html').read_text().replace(
        '/*DATA*/',json.dumps(data,allow_nan=False,separators=(',',':')))


if __name__=='__main__':
    exe = Path(sys.argv[1])/'albatross'
    cases = {}
    with tempfile.TemporaryDirectory() as work:
        for name in ('front','front-control','timeout'):
            path = Path(work)/name
            subprocess.run([exe,'--record-tern-'+name,path],check=True,timeout=60)
            cases[name] = audit(exe,path)
    print(report(cases),end='')
