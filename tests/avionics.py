"""Cross-check Tern sensor availability and the two-byte timing counterexample."""
from math import hypot, pi
from pathlib import Path
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from avionics import BYTE, DEVICES, STEP, Trace, capture, experiment, magnetic_field, lab_timing


class Avionics(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        _,cls.rows = capture(sys.argv[1])
        cls.trace = Trace(cls.rows)

    def test_schedule(self):
        for name,d in DEVICES.items():
            seq = self.trace.samples[name]
            self.assertEqual(len(seq),2000//d.period)
            self.assertIsNone(self.trace.latest(name,seq[0].ready_ns-1))
            previous = None
            for i,s in enumerate(seq,1):
                self.assertEqual(s.tick,i*d.period)
                self.assertEqual(s.ready_ns,(i*d.period+d.delay)*STEP)
                self.assertFalse(any(s.clipped))
                if s.ready_ns <= self.trace.end_ns:
                    self.assertIs(self.trace.latest(name,s.ready_ns-1),previous)
                    self.assertIs(self.trace.latest(name,s.ready_ns),s)
                    previous = s
            self.assertIs(self.trace.latest(name,self.trace.end_ns),previous)
            self.assertLess(previous.tick,2000)

    def test_physical_units(self):
        case = experiment(self.trace)
        self.assertEqual(case['edge'],1_035_000_000)
        self.assertEqual(case['prior']['codes'][0],-26)
        rack = case['rack']
        self.assertEqual(rack['IMU']['sample']['codes'],(4,-232,-79,259,9,-2221))
        self.assertEqual(rack['Pitot']['sample']['codes'],(878,))
        self.assertEqual(rack['Barometer']['sample']['codes'],(388787,))
        self.assertEqual(rack['Power']['sample']['codes'],(22200,1485,5504))
        self.assertEqual(rack['GNSS']['sample']['tick'],160)
        self.assertEqual(rack['GNSS']['sample']['codes'],(524729999,134017832,34972,-4,-1892,90))
        self.assertEqual(magnetic_field(0,0,0),(18.,2.,46.))
        for a,b in zip(magnetic_field(0,0,pi/2),(2.,-18.,46.)):
            self.assertAlmostEqual(a,b)
        self.assertAlmostEqual(hypot(*magnetic_field(.4,-.1,.86)),hypot(18,2,46))

    def test_bytes(self):
        # Exhaustive 10 ns phase sweep, including the two simultaneous edges.
        edge = 1_035_000_000
        for offset in range(-24_000,1,10):
            before,after = (205,205,-26),(206,206,4)
            held = before if offset < -8_000 else after
            live = (205,206,-252) if -16_000 <= offset < -8_000 else held
            self.assertEqual(self.trace.read_roll(edge+offset,False),live)
            self.assertEqual(self.trace.read_roll(edge+offset,True),held)
        self.assertIsNone(self.trace.read_roll(2*STEP-12_000,False))
        for start in [-1,self.trace.end_ns-3*BYTE+1]:
            with self.assertRaises(ValueError):
                self.trace.read_roll(start,True)

    def test_stock_timing(self):
        path = Path(__file__).resolve().parents[1]/'docs/evidence/tern-spi.log'
        lines = path.read_text().splitlines()
        self.assertEqual(lab_timing(lines),(320,100))
        for bad in [lines[:-1], lines[:2]+lines[2:3]+lines[2:-1],
                    [line.replace('sclk=1','sclk=0') for line in lines]]:
            with self.assertRaises(ValueError):
                lab_timing(bad)
        for offset in range(-1260,1,10):
            start = 1_035_000_000 + offset
            expected = -26 if offset < -840 else -252 if offset < -420 else 4
            self.assertEqual(self.trace.read_roll(start,False,320,100)[2],expected)
            self.assertEqual(self.trace.read_roll(start,True,320,100)[2],-26 if offset < -420 else 4)

    def test_missed_conversion(self):
        drop = Trace(self.rows,('IMU',206))
        for name in DEVICES:
            if name != 'IMU':
                self.assertEqual(drop.samples[name],self.trace.samples[name])
        self.assertEqual(drop.read_roll(207*STEP-12_000,False),(205,205,-26))
        self.assertEqual(drop.latest('IMU',208*STEP-1).tick,205)
        self.assertEqual(drop.latest('IMU',208*STEP).tick,207)

    def test_range_and_corruption(self):
        gyro = DEVICES['IMU'].fields[0]
        self.assertEqual(gyro.encode(-512),(-32768,False))
        self.assertEqual(gyro.encode(512),(32767,True))
        self.assertEqual(gyro.encode(-513),(-32768,True))
        self.assertEqual(DEVICES['Power'].fields[0].encode(-1),(0,True))
        self.assertEqual(DEVICES['Pitot'].fields[0].encode(-1.5),(-6,False))
        for key,v in [('ax',float('nan')),('seconds',.05),('tick',2)]:
            with self.assertRaises(ValueError):
                Trace([dict(self.rows[0],**{key:v})])


if __name__ == '__main__':
    unittest.main(argv=sys.argv[:1])
