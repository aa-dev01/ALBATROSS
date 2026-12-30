#!/usr/bin/env python3
"""Generate the Tern A1 design review from fresh, paired JSBSim processes."""
import argparse
import csv
from hashlib import sha256
import io
import json
from math import degrees
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, default=ROOT/'build/cloud')
    parser.add_argument('--output', type=Path, required=True, help='Fresh directory for report and CSVs')
    args = parser.parse_args()
    out = args.output
    out.mkdir(parents=True)
    exe = args.build/'dynamics/tern-bench'
    cases = {}
    for mode in ('neutral','roll','pitch','yaw','cut'):
        raw = subprocess.check_output([exe,mode])
        (out/(mode+'.csv')).write_bytes(raw)
        if raw != subprocess.check_output([exe,mode]):
            raise ValueError(f'Changed replay in {mode}')
        rows = list(csv.DictReader(io.StringIO(raw.decode())))
        if len(rows) != 2000 or any(int(r['tick'])!=i for i,r in enumerate(rows,1)):
            raise ValueError('Missing design sample')
        def extract(r):
            return [round(float(r[k]),4) for k in ('agl_m','tas_mps','rpm','shaft_w','remaining_wh')] + [
                round(degrees(float(r[k])),4) for k in ('bank_rad','pitch_rad','heading_rad')] + [
                round(float(r['advance_ratio']),6),round(float(r['prop_load_w']),3),
                round(float(r['thrust_n']),4)]
        cases[mode] = dict(sha256=sha256(raw).hexdigest(), samples=[extract(r) for r in rows])
    for jpg in ['Tern-A1.jpg','Tern-plan.jpg']:
        shutil.copyfile(ROOT/'docs/evidence'/jpg, out/jpg)
    template = Path(__file__).with_suffix('.html').read_text()
    data = json.dumps(cases, separators=(',',':'), allow_nan=False)
    (out/'tern.html').write_text(template.replace('/*DATA*/', data))
    print(out/'tern.html')


if __name__ == '__main__':
    main()
