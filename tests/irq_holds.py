"""Audit the recorded holds and demonstrate the limits of UART equality."""
import json
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools import irq_holds as study

EVIDENCE = ROOT/'docs/evidence'
RUN = json.loads((EVIDENCE/'irq-holds.json').read_text())
REF = json.loads((EVIDENCE/'irq-alignment.json').read_text())
CONTINUOUS = {row['interval_ns']:row for row in REF['rows']}
ROWS = {(r['interval_ns'],r['hold_ns']):r for r in RUN['rows']}


class HoldStudy(unittest.TestCase):
    def test_controls(self):
        self.assertEqual(RUN['inputs'],REF['inputs'])
        self.assertEqual(len(RUN['rows']),25)
        self.assertEqual(list(ROWS),[(q,p) for q in study.QUANTA for p in study.PERIODS])
        for (q,p),r in ROWS.items():
            ref = CONTINUOUS[q]
            windows = r['windows']
            self.assertEqual((windows['reads'],windows['writes']),(152,32))
            if not p:
                self.assertEqual(r['sha256'],ref['sha256'])
                self.assertEqual(r['ticks'],ref['ticks'])
            else:
                self.assertEqual(sum(windows['phases'].values()),25000//p)
            # Either the next scheduled sync or a hold can deliver the edge.
            lag = (-3990)%q
            if p:
                lag = min(lag,(-4960)%p)
            self.assertEqual(r['entries'][0],4960+lag)
            self.assertEqual(r['same'],p not in (8,10) or q==3990)
            for name in ('irq.txt','transfers'):
                self.assertEqual(r['sha256'][name]==ref['sha256'][name],r['same'])
            if p==10:
                for name in ('irq.txt','bus.log','uart.log','transfers'):
                    self.assertEqual(r['sha256'][name],CONTINUOUS[1]['sha256'][name])

    def test_wfi_only_difference_after_first_two_entries(self):
        fine,coarse = ROWS[3993,10],ROWS[3993,8]
        self.assertEqual(fine['entries'],[4960,9990,15020])
        self.assertEqual(coarse['entries'],[4960,9990,15023])
        self.assertEqual(coarse['ticks'],fine['ticks'])
        for name in ('bus.log','uart.log'):
            self.assertEqual(coarse['sha256'][name],fine['sha256'][name])
        self.assertNotEqual(coarse['sha256']['transfers'],fine['sha256']['transfers'])


if __name__ == '__main__':
    unittest.main()
