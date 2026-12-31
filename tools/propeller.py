"""Recompute the pinned JSBSim propeller tables independently in SI."""
import csv
from math import isfinite
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET


def require(test, message):
    if not test:
        raise ValueError(message)


def interpolate(points, x):
    """Piecewise linear. The caller must explicitly handle out-of-domain samples."""
    for (a,y),(b,z) in zip(points,points[1:]):
        if a <= x <= b:
            return y + (z-y)*(x-a)/(b-a)
    raise ValueError(f'No data at {x}')


class Propeller:
    def __init__(self, source):
        xml = ET.parse(Path(source)/'engine/APC_18x8E.xml')
        require(xml.find('diameter').get('unit')=='IN' and xml.find('ixx').get('unit')=='KG*M2',
                'Check propeller units')
        self.diameter = float(xml.findtext('diameter'))*.0254
        self.inertia = float(xml.findtext('ixx'))
        self.tables = {}
        for node in xml.findall('table'):
            points = [tuple(map(float,line.split())) for line in node.findtext('tableData').strip().splitlines()]
            require(len(points)>=2 and all(len(p)==2 and all(map(isfinite,p)) for p in points) and
                    all(a[0]<b[0] for a,b in zip(points,points[1:])), 'Invalid table')
            self.tables[node.get('name')] = points
        require(set(self.tables)=={'C_THRUST','C_POWER','CT_RPM_FACTOR','CP_RPM_FACTOR'},
                'Review propeller corrections')

    def coefficients(self, j, rpm, *, clamp=False):
        outside = False

        def lookup(name, x):
            nonlocal outside
            points = self.tables[name]
            if x<points[0][0] or x>points[-1][0]:
                if not clamp:
                    raise ValueError(f'{name} outside table at {x}')
                outside = True
                x = max(points[0][0],min(x,points[-1][0]))
            return interpolate(points,x)

        ct = lookup('C_THRUST',j)*lookup('CT_RPM_FACTOR',rpm)
        cp = lookup('C_POWER',j)*lookup('CP_RPM_FACTOR',rpm)
        return ct,cp,outside


def audit(exe,tape):
    process = subprocess.run([exe,'--audit-tern',tape],capture_output=True,check=True,text=True,timeout=60)
    records = [{k:float(v) for k,v in row.items()} for row in csv.DictReader(process.stdout.splitlines())]
    require(records and all(i==r['tick'] and all(map(isfinite,r.values()))
                            for i,r in enumerate(records,1)), 'Invalid observer data')
    return records
