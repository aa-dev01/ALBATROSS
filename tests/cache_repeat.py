"""Reproduce the paired control chart and check the recorded crossover design."""
import json
from pathlib import Path
import sys
import unittest
from xml.etree import ElementTree

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools import cache_repeat as repeat

EVIDENCE = ROOT/'docs/evidence'
RUN = json.loads((EVIDENCE/'cache-repeat.json').read_text())
ORIGINAL = json.loads((EVIDENCE/'dispatch.json').read_text())


class CacheRepeat(unittest.TestCase):
    def test_control_and_order(self):
        for key in ('sha256','observations','source_sha256','dtb_sha256','cpu','cpus'):
            self.assertEqual(RUN[key], ORIGINAL[key])
        self.assertEqual(repeat.select('control'), repeat.select('same'))
        self.assertEqual(repeat.select('cache')['direct'],repeat.select('control')['direct'])
        self.assertNotEqual(repeat.select('cache')['emulator'],repeat.select('control')['emulator'])
        for label in ('microscope','sleep'):
            self.assertEqual(set(RUN['irq'][label]),{'control','cache'})
        trials = []
        for mode,count in (('idle',6),('loaded',4)):
            plan = list(repeat.schedule(mode=='loaded'))
            self.assertEqual(len(plan),2*count)
            for i in range(count):
                block = plan[2*i:2*i+2]
                self.assertEqual({name for name,_ in block},{f'{i+1}-same', f'{i+1}-cache'})
                for name,order in block:
                    key = f'{mode}-{name}'
                    trials.append(key)
                    self.assertEqual(order[i%2],'control')
                    self.assertEqual(list(order),list(RUN['cases'][key]))
                    repeat.study.check_load(RUN['load'][key], RUN['cpu'], RUN['cpus'], mode=='loaded')
                    for case in RUN['cases'][key].values():
                        self.assertNotIn('profile',case)
                        self.assertGreaterEqual(case['threads'],2)
                        self.assertGreater(case['user_us'],0)
                        marks = case['releases_ns']
                        self.assertEqual(len(marks),4)
                        self.assertEqual(max(b-a for a,b in zip(marks,marks[1:])),case['p99_ns'])
        self.assertEqual(trials,list(RUN['cases']))
        self.assertEqual(trials,list(RUN['load']))

    def test_signed_changes_and_plot(self):
        sample = dict(cases={'idle-1-cache':{'control':100,'cache':75},
                             'idle-2-cache':{'cache':125,'control':100}})
        self.assertEqual(repeat.changes(sample,'idle','cache',float),[-25.,25.])
        chart = repeat.plot(RUN)
        self.assertEqual(chart,(EVIDENCE/'cache-repeat.svg').read_text())
        self.assertEqual(len(ElementTree.fromstring(chart).findall('.//{*}circle')),20)


if __name__ == '__main__':
    unittest.main()
