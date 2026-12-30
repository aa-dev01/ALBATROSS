"""Verify retained pin-level evidence without a lab installation."""
from copy import deepcopy
from hashlib import sha256
import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from imu import ROOT, MODES, EDGE, audit, conversions


class Evidence(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        html = (ROOT/'docs/evidence/imu.html').read_text()
        cls.data = json.JSONDecoder().raw_decode(html.split('const data=',1)[1])[0]
        cls.codes = conversions(sys.argv[1])

    def test_retained(self):
        self.assertEqual(self.data['edge'],EDGE)
        self.assertEqual(self.data['codes'],list(map(list,self.codes)))
        self.assertEqual(set(self.data['runs']),set(MODES))
        for mode,run in self.data['runs'].items():
            events = run['events']
            audit(events,mode,self.codes)
            raw = 'ps,event,value\n'+''.join(f'{t},{k},{v}\n' for t,k,v in events)
            self.assertEqual(sha256(raw.encode()).hexdigest(),run['sha256'])

    def test_faults(self):
        original = self.data['runs']['during']['events']
        for name in ('sample','boundary','rx_request','rx_response','returned','drdy','ready_after','select'):
            with self.subTest(name=name):
                events = deepcopy(original)
                row = next(e for e in events if e[1]==name)
                row[2] ^= 1
                with self.assertRaises(ValueError):
                    audit(events,'during',self.codes)
        with self.assertRaises(ValueError):
            audit(original[:-1],'during',self.codes)
        with self.assertRaises(ValueError):
            audit(original,'missed',self.codes)
        shifted = deepcopy(original)
        next(e for e in shifted if e[1]=='sample')[0] += 1
        with self.assertRaises(ValueError):
            audit(shifted,'during',self.codes)

    def test_consistent_but_wrong(self):
        # Flip the same returned bit at the pin, bus and host. Only comparison
        # with the original conversion now exposes the mixed sensor reading.
        events = deepcopy(self.data['runs']['during']['events'])
        for name,i in [('sample',39),('rx_response',4),('returned',4)]:
            [e for e in events if e[1]==name][i][2] ^= 1
        with self.assertRaisesRegex(ValueError,'torn conversion'):
            audit(events,'during',self.codes)


if __name__ == '__main__':
    unittest.main(argv=sys.argv[:1])
