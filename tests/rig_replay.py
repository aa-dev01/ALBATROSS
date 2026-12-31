"""Fresh flights against archived selections and the optional combined SystemC fixture."""
from pathlib import Path
import json
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from rig import (CASES, EVIDENCE, Case, audit_excerpt, capture, differences, excerpt, live,
                 observed_pulses, prepare, replay, report, split)

BUILD = Path(sys.argv[1])


class Rig(unittest.TestCase):
    def test_archive(self):
        self.assertEqual(report(BUILD,EVIDENCE),(EVIDENCE.parent/'rig.html').read_text())
        data = json.loads((EVIDENCE/'clean.json').read_text())
        data['spi']['207'] = data['spi']['207'].replace('rx_response,4;', 'rx_response,5;',1)
        with self.assertRaises(ValueError):
            audit_excerpt(BUILD,Case(),data)

    def test_control(self):
        clean = prepare(BUILD,Case())
        self.assertEqual(capture(BUILD/'dynamics/tern-bench')[1],
                         [{k:v for k,v in r.items() if not k.endswith('_norm')} for r in clean['rows']])
        lost = prepare(BUILD,Case(right='lost'))
        self.assertEqual(clean['rows'][:200],lost['rows'][:200])
        self.assertEqual(lost['rows'][200]['right_norm'],0)
        self.assertEqual(clean['rows'][200]['right_norm'],.015)
        self.assertEqual(prepare(BUILD,Case(right='late'))['rows'][200]['right_norm'],.014997)
        self.assertEqual(prepare(BUILD,Case(jam=True))['rows'][223]['right_norm'],0)
        self.assertEqual(prepare(BUILD,Case(lag=True))['rows'][200]['right_norm'],.0075)
        cut = prepare(BUILD,Case(outage=True))
        self.assertEqual(cut['rows'][200]['shaft_w'],0)
        self.assertEqual(cut['rows'][248]['shaft_w'],270)
        for option,field in [('noise','imu'),('drift','imu'),('blockage','slow'),
                             ('miss','imu'),('omit_shaft','edges'),('gnss_fault','edges')]:
            changed = prepare(BUILD,Case(**{option:'missing' if option=='gnss_fault' else True}))
            self.assertEqual(clean['world'],changed['world'])
            self.assertNotEqual(clean[field],changed[field])
        self.assertNotEqual(prepare(BUILD,Case(noise=True,seed=1))['imu'],
                            prepare(BUILD,Case(noise=True,seed=2))['imu'])

    def test_malformed(self):
        for edges in [[(1001,2,1)],[(1000,7,1)],[(1000,2,0)],[(1000,2,1)],
                      [(1000,2,1),(2000,2,1)],[(2000,2,1),(1000,2,0)]]:
            with self.assertRaises(ValueError):
                observed_pulses(edges)
        for raw in [b'2,pin0,1\n',b'0,pin00,1\n',b'1000,pin4,0']:
            with self.assertRaises(ValueError):
                split(raw)


def combined(lab):
    with tempfile.TemporaryDirectory() as work:
        base = None
        for key,case in CASES.items():
            dest = Path(work)/key
            live(BUILD,lab,dest,case)
            if excerpt(dest)!=json.loads((EVIDENCE/(key+'.json')).read_text()):
                raise ValueError('Live trace changed')
            current = replay(BUILD,dest)
            if base is None:
                base = current
            diff = differences(base,current)
            lost = case.right=='lost'
            expected = dict(world_tick=201 if lost else None,discrete_ns=998440000 if lost else None,
                            spi_ns=1015002100 if lost else None,
                            i2c_ns=1050000000 if lost else 1999906500 if case.bus=='held' else None)
            if diff!=expected:
                raise ValueError(f'Unexpected divergence {diff}')
        # Identical PWM inputs, with one additional host enable in the second trial.
        branches = []
        for mode in ('timeout','reenable'):
            dest = Path(work)/mode
            live(BUILD,lab,dest,Case(right=mode))
            branches.append(replay(BUILD,dest))
        if differences(*branches)!=dict(world_tick=217,discrete_ns=1090822160,
                                       spi_ns=1095004740,i2c_ns=1110000000):
            raise ValueError('Unexpected recovery history')
        cmd = [BUILD/'board/tern-rig',lab/'vzlab_spi_native.so',BUILD/'board/libtern-imu.so',
               lab/'vzlab_i2c_native.so',BUILD/'board/libtern-pressure.so','shared-clean']
        for bad in [b'1 1 4\n', b'2 0\n',b'1 0 extra\n',base[0]['payload']+b'1 9 2\n']:
            result = subprocess.run(cmd,input=bad,capture_output=True,timeout=10)
            if result.returncode!=1 or result.stdout:
                raise ValueError('Accepted malformed input')


if __name__=='__main__':
    if len(sys.argv)==3:
        combined(Path(sys.argv[2]))
    else:
        unittest.main(argv=[sys.argv[0]])
