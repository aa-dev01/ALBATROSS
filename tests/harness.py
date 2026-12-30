"""Portable controls for the five-channel Tern replay and retained I2C measurements."""
import csv
import io
import json
from pathlib import Path
import subprocess
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from harness import BUS, EVIDENCE, ROOT, audit, compare, decode, shaft_edges, stimulus, tape

EXE = Path(sys.argv.pop(1))


class Harness(unittest.TestCase):
    def test_arrival(self):
        for delta,slot,offset in [(-1,199,4999),(0,200,0),(1,200,1),(None,204,0)]:
            p = list(stimulus(delta))
            actual = list(decode(p))
            whole = list(decode(p,True))
            first = next(i for i,row in enumerate(actual) if row[6]==1560)
            self.assertEqual((first,actual[first][5]),(slot,offset))
            self.assertEqual(next(i for i,row in enumerate(whole) if row[6]==1560),
                             slot+int(offset>0))
            self.assertEqual(actual[slot+1][5:7],(0,1560))
            self.assertTrue(all(a[:5]+a[7:]==b[:5]+b[7:] for a,b in zip(actual,whole,strict=True)))

    def test_bad_pulses(self):
        valid = list(stimulus(0))
        for bad in [('left',0,1500),('right',1000,1999),('motor',2000,4001),
                    ('wrong',1000,2500),('right',1000,2499.5)]:
            with self.assertRaises(ValueError):
                list(decode([bad,*valid]))
        for pulses in [valid[:-15],valid[10:],valid[:3]+valid,valid[:6]+valid[16:],
                       [('left',1,1201),('left',1500,3000),*valid]]:
            with self.assertRaises(ValueError):
                list(decode(pulses))

    def test_invalid_tapes_are_rejected_before_output(self):
        data = tape(stimulus(0))
        for bad in [data[:-100],data+b'\n',data.replace(b'1 0 ',b'2 0 ',1),
                    data.replace(b'0 1500',b'5000 1500',1),data.replace(b'0 1300',b'-1 1300',1),
                    data.replace(b'0 1300',b'0 2001',1),data.replace(b'0 1500',b'0 999',1)]:
            p = subprocess.run([EXE,'pulses','--sources'],input=bad,capture_output=True,timeout=10)
            self.assertEqual((p.returncode,p.stdout),(1,b''))

    def test_mechanics(self):
        # Trace all outputs. Opposing normalized inputs cancel in the roll model.
        pulses = list(stimulus(0))
        for i,(name,start,end) in enumerate(pulses):
            if 1_000_000 <= end < 1_200_000:
                pulses[i] = name,end-{'left':1560,'right':1440,'elevator':1560,
                                      'motor':1000,'rudder':1440}[name],end
        raw = subprocess.check_output([EXE,'pulses','--sources'],input=tape(pulses),timeout=10)
        rows = list(csv.DictReader(io.StringIO(raw.decode())))
        self.assertEqual([float(rows[200][k]) for k in ('pitch','left_norm','right_norm','roll','yaw','throttle')],
                         [.015,.015,-.015,0,-.0125,.29375])
        self.assertEqual([float(rows[210][k]) for k in ('pitch','yaw','roll')],[.12,-.12,0])
        self.assertEqual(float(rows[239]['throttle']),.05)
        self.assertEqual(float(rows[240]['throttle']),.05625)

    def test_shaft(self):
        edges = list(shaft_edges([dict(rpm=5200)]*2000))
        self.assertEqual(len(edges),866)
        self.assertEqual(edges,[round(i*60e9/5200) for i in range(1,867)])
        with self.assertRaises(ValueError):
            list(shaft_edges([dict(rpm=30000)]))

    def test_report(self):
        html = (ROOT/'docs/evidence/harness.html').read_text()
        data = json.JSONDecoder().raw_decode(html.split('const data=',1)[1])[0]
        cases = compare(EXE)
        # Compare plotted measurements at display resolution across architectures.
        for name,c in cases.items():
            self.assertEqual(c['first'],data['cases'][name]['first'])
            self.assertEqual(c['edges'],data['cases'][name]['edges'])
            self.assertAlmostEqual(c['maxShiftNs'],data['cases'][name]['maxShiftNs'],delta=1)
            for row,stored in zip(c['rows'],data['cases'][name]['rows'],strict=True):
                for a,b in zip(row,stored,strict=True):
                    self.assertAlmostEqual(a,b,places=5)
        self.assertEqual([cases[k]['rows'][11][3] for k in ('tie','late','grid_late','lost')],[4,4,-11,-42])
        self.assertEqual(cases['late']['rows'][5][1],-.269946)
        self.assertEqual(cases['grid_late']['rows'][5][1],0)
        self.assertEqual(cases['lost']['first']['IMU'],203)
        for mode in BUS:
            raw = (EVIDENCE/(mode+'.csv')).read_bytes()
            self.assertEqual(audit(mode,raw),data['bus'][mode])
            for bad in [raw[:-1],raw+raw,raw.replace(b',1,18,0,',b',1,18,1,',1),
                        raw.replace(b',3,18,0,1,328,9',b',3,18,0,1,329,9',1)
                           .replace(b'51350000',b'51350001',1)]:
                with self.assertRaises(ValueError):
                    audit(mode,bad)


if __name__=='__main__':
    unittest.main()
