"""Portable GNSS controls and optional SystemC signal fixture."""
from pathlib import Path
import subprocess
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from gnss import (ROOT, PHASE, STEP, Trace, analyse, audit, campaign, capture, elapsed,
                  message, serial, transmit)
from signal_tape import END, observe

BUILD = Path(sys.argv.pop(1))
LIVE = '--systemc' in sys.argv
if LIVE:
    sys.argv.remove('--systemc')


class GNSS(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.samples = Trace(capture(BUILD/'dynamics/tern-bench')[1]).samples['GNSS']

    def test_reference(self):
        self.assertEqual(campaign(BUILD,LIVE),(ROOT/'docs/evidence/gnss.html').read_text())

    def test_boundary(self):
        clean = serial(self.samples)
        records = audit(self.samples,clean,PHASE,False,'clean')
        chosen = records[4]
        self.assertEqual(chosen,dict(acquired=1000000000,ready=1120000000,
                                     start=1123000000,stop=1125083333,
                                     wire='a55a13011f46be8e07fcf0f700008887fffaf87f0073ae6a'))
        self.assertEqual(elapsed(230),1996528)
        self.assertEqual([x for x in clean if x[0]==1124996528],[(1124996528,0,0)])
        for fault,length in [('missing',0),('short',46)]:
            tape = serial(self.samples,PHASE,False,fault)
            rows = audit(self.samples,tape,PHASE,False,fault)
            self.assertEqual(len(rows[4]['wire']),length)
            self.assertEqual(rows[:4]+rows[5:],records[:4]+records[5:])
            self.assertEqual([x for x in tape if x[0]>=1125000000 and x[0]<1320000000],[])
            with self.assertRaises(ValueError):
                audit(self.samples,tape,PHASE,False,'clean')

    def test_invalid_fix(self):
        raw = message(self.samples[0].codes,False)
        self.assertEqual(raw[3:22],bytes(19))
        self.assertEqual(raw,message(self.samples[3].codes,False))

    def test_bad_waveform(self):
        raw = bytearray(message(self.samples[4].codes))
        events = list(transmit(0,raw))
        raw[4] ^= 1
        with self.assertRaisesRegex(ValueError,'CRC'):
            list(analyse(list(transmit(0,raw))))
        with self.assertRaises(ValueError):
            list(analyse([(1,0,0)]+events[1:]))
        with self.assertRaises(ValueError):
            list(analyse(events[:-1]))

    @unittest.skipUnless(LIVE,'SystemC only')
    def test_window(self):
        exe = BUILD/'board/signal-bench'
        observe([(0,0,0),(STEP,0,1),(STEP,1,1),(END-1,1,0)],exe)
        for bad in [b'0 0 1\n',b'0 2 0\n',b'1 1 1\n1 1 0\n',b'5 0 0\n4 0 1\n',
                    b'10000000000 0 0\n',b'3 0 0 extra\n']:
            proc = subprocess.run([exe,'stepped'],input=bad,capture_output=True,timeout=10)
            self.assertEqual((proc.returncode,proc.stdout),(1,b''))


if __name__=='__main__':
    unittest.main()
