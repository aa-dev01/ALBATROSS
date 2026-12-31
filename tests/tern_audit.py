"""Replay model v1 and v2, check physical units, table boundaries and pre-step ordering."""
from math import degrees, isclose, pi
from pathlib import Path
import json
import subprocess
import sys
import tempfile

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from propeller import Propeller, audit, require

from flight_audit import report
from prop_study import ARCHIVE, PINS, estimate, verified

exe,source = sys.argv[1:]
prop = Propeller(source)
for name,points in prop.tables.items():
    expected = (1000,13000) if 'RPM' in name else (0,.5867)
    require((points[0][0],points[-1][0])==expected,'Review native table warning bounds')


def check_load(rows):
    rpm = 5200
    first = 0
    for i,r in enumerate(rows,1):
        require(rpm==r['eval_rpm'],f'Post-step RPM used at {i}')
        ct,cp,outside = prop.coefficients(r['advance_ratio'],rpm,clamp=True)
        if outside and not first:
            first = i
        require(r['outside_table']==outside and r['first_outside']==first,f'Unmarked clamp at {i}')
        n,d,rho = rpm/60,prop.diameter,r['rho_kg_m3']
        require(isclose(ct*rho*n**2*d**4,r['thrust_n'],abs_tol=1e-8),f'Thrust mismatch at {i}')
        # JSBSim and the deck round the hp conversion to 745.7 W.
        require(isclose(cp*rho*n**3*d**5,r['prop_load_w'],rel_tol=3e-7),f'Load mismatch at {i}')
        # Forward Euler rotor update, checked against SI inertia. The pinned
        # unit conversion for inertia (1.35594 kg m²/slug ft²) is rounded.
        omega = rpm*2*pi/60
        expected = (r['shaft_w']-r['prop_load_w'])*.005/prop.inertia/omega
        require(isclose((r['rpm']-rpm)*2*pi/60,expected,rel_tol=1e-4,abs_tol=1e-10),
                f'Rotor balance at {i}')
        rpm = r['rpm']
    return first


with tempfile.TemporaryDirectory() as work:
    cases = {}
    for case in ('neutral','timeout','reenable','front','front-control'):
        path = Path(work)/case
        subprocess.run([exe,'--record-tern-'+case,path],check=True,timeout=60)
        rows = cases[case] = audit(exe,path)
        require(len(rows)==(12000 if case=='neutral' else 2000),'Short recording')
        require(check_load(rows)==(355 if case=='timeout' else 0),'Unexpected coverage '+case)
    a,b = cases['front'],cases['front-control']
    require(a[0]==b[0] and a[949]['air_roll']>0.2,'Gust inputs changed')
    peak = max((abs(degrees(x['bank_rad']-y['bank_rad'])),x['tick']) for x,y in zip(a,b))
    require(peak[1]==893 and abs(peak[0]-4.018589)<1e-5,'Gust response changed')
    # Original v1 with gradient enabled was the control plus the requested
    # switch bit. The recorded nine wind samples were already present.
    old = Path(work)/'legacy'
    lines = (Path(work)/'front-control').read_text().splitlines()
    lines[1:-1] = [line.replace(' 4096 ',' 12288 ',1) for line in lines[1:-1]]
    old.write_text('\n'.join(lines)+'\n')
    legacy = audit(exe,old)
    require(legacy==[dict(r,legacy_wing=1) for r in b],'Historical replay changed')
    old.write_text(old.read_text().replace('airborne-v1','airborne-v2'))
    failure = subprocess.run([exe,'--audit-tern',old],capture_output=True,timeout=60)
    require(failure.returncode and b'Divergence' in failure.stderr and not failure.stdout,
            'Accepted relabelled physics')

# Offline evidence stays reproducible without downloading the external studies.
require(report({k:cases[k] for k in ('front','front-control','timeout')})==
        (ARCHIVE.parent/'flight-audit.html').read_text(),'Flight audit viewer changed')
study = json.loads(ARCHIVE.read_text())
point = study['initial']
r = cases['neutral'][0]
require(point['rpm']==r['eval_rpm'] and point['shaft_w']==r['shaft_w'] and
        point['jsbsim']['load_w']==round(r['prop_load_w'],4) and
        point['jsbsim']['thrust_n']==round(r['thrust_n'],4),'Stale reference point')
require(max(point[k]['load_w'] for k in ('jsbsim','apc'))<r['shaft_w']<min(point['uiuc_corner_w'])
        and min(point['uiuc_corner_w'])<=point['uiuc']['load_w']<=max(point['uiuc_corner_w']),
        'Review initial shaft power comparison')
require(set(study['coefficient_errors'])==set(PINS),'Incomplete sweep summary')
curves = {5028:[(.1,1,2),(.5,3,4)],6013:[(.2,5,6),(.6,7,8)]}
require(estimate(curves,5520.5,.3)==(3.75,4.75),'Incorrect two-axis interpolation')
for rpm,j in [(5027,.3),(6014,.3),(5200,.19),(5200,.51)]:
    require(estimate(curves,rpm,j) is None,'Extrapolated a tunnel result')
with tempfile.TemporaryDirectory() as work:
    name = next(iter(PINS))
    (Path(work)/name).write_text('Damaged data')
    try:
        verified(Path(work),name,'',PINS[name],False)
    except ValueError:
        pass
    else:
        raise ValueError('Accepted changed tunnel measurements')
