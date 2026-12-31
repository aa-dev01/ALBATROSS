"""Independent UIUC APC-E 18x8 comparison. No measured value enters flight dynamics."""
import argparse
from hashlib import sha256
import json
from math import isfinite
from pathlib import Path
from statistics import mean, median
import subprocess
import tempfile

from propeller import Propeller, audit, interpolate, require

ROOT = Path(__file__).resolve().parents[1]
PINS = json.loads((ROOT/'tools/uiuc_18x8.json').read_text())
BASE = 'https://m-selig.ae.illinois.edu/props/volume-4/data/'
APC = 'https://www.apcprop.com/files/PER3_18x8E.dat'
APC_PIN = '289ffc9a1107b8a1bd6c1e6616df6a4056c6aaaa6e70c50778e3c5384e0fd30f'
ARCHIVE = ROOT/'docs/evidence/prop-study.json'


def verified(folder,name,url,pin,fetch):
    path = folder/name
    if not path.exists() and fetch:
        raw = subprocess.check_output(['curl','-fsSL','--proto','=https','--max-time','30',
                                       '--max-filesize','131072',url],timeout=35)
        require(sha256(raw).hexdigest()==pin,f'Unexpected download for {name}')
        folder.mkdir(parents=True,exist_ok=True)
        with path.open('xb') as f:
            f.write(raw)
    data = path.read_bytes()
    require(sha256(data).hexdigest()==pin,f'Changed data for {name}')
    return data


def read_sweep(folder,name,fetch):
    data = verified(folder,name,BASE+name,PINS[name],fetch)
    header,*lines = data.decode('ascii').splitlines()
    static = '_static_' in name
    require(header.split()==('RPM CT CP' if static else 'J CT CP eta').split(),'Unknown columns')
    rows = [tuple(map(float,s.split())) for s in lines if s.strip()]
    require(rows and all(len(r)==len(header.split()) and all(map(isfinite,r)) for r in rows),
            'Malformed measurement')
    # Some files end with exact copies of one row. Give each distinct row one vote.
    unique = sorted(set(rows))
    return unique,len(rows)-len(unique)


def summary(deltas):
    return dict(count=len(deltas),bias=round(mean(deltas),8),
                mae=round(mean(map(abs,deltas)),8),max_abs=round(max(map(abs,deltas)),8))


def estimate(sweeps,rpm,j,lo=5028,hi=6013):
    # Only the two advancing-flow sweeps covering the initial cruise point.
    # Require both to bracket J. Outside this overlap there is no estimate.
    if not lo<=rpm<=hi or not all(sweeps[n][0][0]<=j<=sweeps[n][-1][0] for n in (lo,hi)):
        return None
    def at(n,k):
        return interpolate([(r[0],r[k]) for r in sweeps[n]],j)
    return tuple(interpolate([(lo,at(lo,k)),(hi,at(hi,k))],rpm) for k in (1,2))


def manufacturer(folder,fetch):
    raw = verified(folder,'apc.dat',APC,APC_PIN,fetch)
    rpm = None
    result = {}
    for line in raw.decode('ascii').splitlines():
        fields = line.split()
        if fields[:3]==['PROP','RPM','=']:
            rpm = int(fields[-1])
            result[rpm] = []
        elif rpm and fields and fields[0][0].isdigit():
            j,ct,cp = (float(fields[i]) for i in (1,3,4))
            result[rpm].append((j,ct,cp))
    require(all(len(result[n])==30 for n in (5000,6000,10000)), 'Missing APC curves')
    return result


def start_point(r,sweeps,apc):
    rpm,j = r['eval_rpm'],r['advance_ratio']
    n,d,rho = rpm/60,18*.0254,r['rho_kg_m3']
    force = rho*n**2*d**4
    power = force*n*d
    def prediction(ct,cp):
        return dict(thrust_n=round(ct*force,4),load_w=round(cp*power,4),
                    surplus_w=round(r['shaft_w']-cp*power,4))
    # A separate bound using the four source CPs. No fitted curve or
    # monotonicity assumption. This bounds convex interpolation only.
    corners = []
    for speed in (5028,6013):
        curve = sweeps[speed]
        for a,b in zip(curve,curve[1:]):
            if a[0]<=j<=b[0]:
                corners.extend([a[2]*power,b[2]*power])
                break
    require(len(corners)==4,'No initial bracket')
    return dict(rpm=rpm,j=round(j,8),density=round(rho,8),shaft_w=r['shaft_w'],
                jsbsim=prediction(r['thrust_n']/force,r['prop_load_w']/power),
                apc=prediction(*estimate(apc,rpm,j,5000,6000)),
                uiuc=prediction(*estimate(sweeps,rpm,j)),
                uiuc_corner_w=sorted(round(w,4) for w in corners))


def compare(prop,folder,fetch):
    sweeps,groups = {},{}
    for name in PINS:
        rows,duplicates = read_sweep(folder,name,fetch)
        static = '_static_' in name
        if not static:
            speed = int(Path(name).stem.split('_')[-1])
            sweeps[speed] = rows
        ct_error,cp_error = [],[]
        excluded = 0
        for row in rows:
            x,ct,cp = row[:3]
            j,rpm = (0,x) if static else (x,speed)
            pred_ct,pred_cp,outside = prop.coefficients(j,rpm,clamp=True)
            if outside:
                excluded += 1
                continue
            ct_error.append(pred_ct-ct)
            cp_error.append(pred_cp-cp)
        groups[name] = dict(duplicates=duplicates,excluded=excluded,ct=summary(ct_error),cp=summary(cp_error))
    return sweeps,groups


def trajectory(rows,sweeps):
    thrust,load = [],[]
    first = None
    for r in rows:
        rpm,j = r['eval_rpm'],r['advance_ratio']
        overlap = estimate(sweeps,rpm,j)
        if overlap is None or r['outside_table']:
            continue
        ct,cp = overlap
        n,d,rho = rpm/60,18*.0254,r['rho_kg_m3']
        ref_t,ref_p = ct*rho*n**2*d**4,cp*rho*n**3*d**5
        thrust.append(r['thrust_n']-ref_t)
        load.append(r['prop_load_w']-ref_p)
        if first is None:
            first = dict(tick=int(r['tick']),rpm=round(rpm,3),j=round(j,6),
                         model_n=round(r['thrust_n'],3),reference_n=round(ref_t,3),
                         model_w=round(r['prop_load_w'],3),reference_w=round(ref_p,3))
    require(first is not None,'No common operating points')
    return dict(samples=len(rows),overlap=len(load),first=first,
                median_delta_n=round(median(thrust),4),median_delta_w=round(median(load),4),
                outside_jsbsim=sum(int(r['outside_table']) for r in rows))


def study(build,folder,fetch=False):
    prop = Propeller(build/'_deps/jsbsim-src')
    sweeps,groups = compare(prop,folder,fetch)
    apc = manufacturer(folder,fetch)
    flights = {}
    with tempfile.TemporaryDirectory() as work:
        for case in ('neutral','timeout','reenable','front','front-control'):
            path = Path(work)/case
            exe = build/'albatross'
            subprocess.run([exe,'--record-tern-'+case,path],check=True,timeout=60)
            rows = audit(exe,path)
            if case=='neutral':
                initial = start_point(rows[0],sweeps,apc)
            flights[case] = trajectory(rows,sweeps)
    return dict(source=BASE,manufacturer=APC,initial=initial,coefficient_errors=groups,flights=flights)


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build',type=Path,default=ROOT/'build/cloud')
    parser.add_argument('--data',type=Path,default=ROOT/'.deps/uiuc-18x8')
    parser.add_argument('--fetch',action='store_true',help='Fetch missing files and verify before saving')
    parser.add_argument('--check',action='store_true',help='Compare with the published study')
    args = parser.parse_args()
    result = study(args.build,args.data,args.fetch)
    if args.check:
        require(json.loads(ARCHIVE.read_text())==result,'Propeller comparison changed')
        print('Reproduced APC, ten UIUC series and five Tern comparisons')
    else:
        print(json.dumps(result,indent=2,allow_nan=False))
