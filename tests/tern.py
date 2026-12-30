"""Regression checks for the airborne design study. No flight-level verdict."""
import csv
import io
from math import isclose, isfinite
from pathlib import Path
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'dynamics/tern'))
from geometry import properties, design


def check(ok, message):
    if not ok:
        raise ValueError(message)


p = properties(design)
xml = ET.parse(ROOT/'dynamics/tern/Tern.xml')
for path, value in [('metrics/wingspan',design['wing']['span']),('metrics/wingarea',p['area']),
                    ('metrics/chord',p['chord']),('mass_balance/emptywt',p['mass']),
                    ('mass_balance/location/x',p['cg_x']),('mass_balance/location/z',p['cg_z'])]:
    check(isclose(float(xml.findtext(path)),value),f'Geometry mismatch for {path}')
for k in ('ixx','iyy','izz','ixz'):
    check(isclose(float(xml.findtext('mass_balance/'+k)),p[k]),'Inertia mismatch')
check(p['ixx']*p['izz']>p['ixz']**2 and min(p[k] for k in ('ixx','iyy','izz'))>0,
      'Indefinite inertia tensor')
check(xml.find('propulsion/engine/thruster').get('file') == design['propeller'], 'Wrong propeller')
for gain in xml.findall('flight_control/channel/*'):
    check(gain.tag == 'pure_gain' and gain.findtext('input').endswith('-cmd-norm'),
          'Unexpected input to manual surface travel')

exe = sys.argv[1]
runs = {}
for mode in ('neutral','pitch','roll','yaw','cut'):
    first,second = [subprocess.check_output([exe,mode]) for _ in range(2)]
    check(first == second, f'Nonrepeatable {mode} boot')
    rows = [{k:float(v) for k,v in row.items()} for row in csv.DictReader(io.StringIO(first.decode()))]
    check(len(rows)==2000, 'Incomplete flight')
    pack = design['pack']
    energy = pack['nominal_v']*pack['capacity_ah']
    for i,r in enumerate(rows,1):
        check(all(map(isfinite,r.values())) and r['tick']==i and r['seconds']==i/200,'Invalid sample')
        check(isclose(r['shaft_w'],design['motor_w']*r['throttle'],abs_tol=1e-8),'Power mismatch')
        energy -= (r['shaft_w']/pack['efficiency']+pack['hotel_w'])/720000
        check(isclose(energy,r['remaining_wh']),'Energy mismatch')
    runs[mode] = rows
    check(rows[:200] == runs['neutral'][:200],'Changed before pilot input')
for mode,rate in [('pitch','q_rad_s'),('roll','p_rad_s'),('yaw','r_rad_s')]:
    check(runs[mode][239][rate]>runs['neutral'][239][rate], 'Reversed '+mode+' response')
check(runs['cut'][247]['shaft_w'] == 0 and runs['cut'][247]['rpm']>0,'Expected a windmilling propeller')
check(runs['cut'][-1]['remaining_wh']>runs['neutral'][-1]['remaining_wh'],'Motor cut did not save energy')
check(subprocess.run([exe,'invalid'],capture_output=True).returncode != 0,'Unexpected scenario')
print('Tern A1 geometry, five replay pairs, energy, control signs and motor cut checked')
