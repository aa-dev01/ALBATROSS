"""Reproduce the interrupt phase analysis without a board build."""
import copy
import json
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools import irq_alignment as scan
from tools import clock_diff

EVIDENCE = ROOT/'docs/evidence'
RUN = json.loads((EVIDENCE/'irq-alignment.json').read_text())
ROWS = {r['interval_ns']:r for r in RUN['rows']}


class Alignment(unittest.TestCase):
    def test_schedule(self):
        old = json.loads((EVIDENCE/'dispatch.json').read_text())
        for name,value in RUN['inputs'].items():
            self.assertEqual(value,old['sha256'][name])
        self.assertEqual(RUN['calibration'], dict(gaps_ns=[3990,3990],candidate_ns=3990))
        self.assertEqual([x['interval_ns'] for x in RUN['rows']], scan.intervals(3990))
        self.assertEqual(len(ROWS),81)
        self.assertEqual(sum(r['match'] for r in ROWS.values()),32)
        for q,r in ROWS.items():
            scan.validate(r,3990,ROWS[1]['first'])
            self.assertEqual(r['match'],3990%q==0)
            self.assertEqual(r['insns']+r['idle_ns']+r['wait_ns'],25000)
            self.assertEqual(r['first']['read_ns'],(r['request_ns']//10+2)*10)
            self.assertEqual(r['first']['tick'],r['ticks'][0])
            self.assertEqual(r['first']['tick'],r['first']['read_ns']//10-39)
            for name in ('transfers','irq.txt'):
                self.assertEqual(r['sha256'][name]==ROWS[1]['sha256'][name],r['match'])
        for name in ('bus.log','uart.log'):
            self.assertEqual([q for q,r in ROWS.items() if not r['match'] and
                              r['sha256'][name]==ROWS[1]['sha256'][name]], [11,1331,3993])

    def test_changed_evidence(self):
        for key in ('edge_ns','receipt_ns','entry_ns','pc'):
            bad = copy.deepcopy(ROWS[3993])
            bad['first'][key] = ROWS[1]['first'][key] if key=='pc' else bad['first'][key]+1
            with self.assertRaises(ValueError):
                scan.validate(bad,3990,ROWS[1]['first'])
        self.assertEqual(scan.predict(4001,3990,'1002fc'),(11,'1002fc'))
        self.assertNotEqual(ROWS[4001]['ticks'][0],459)

    def test_same_uart_different_instruction(self):
        left = scan.ARCHIVE/'aligned'
        right = scan.ARCHIVE/'same-uart'
        for folder,q in ((left,3990),(right,3993)):
            stats = scan.clock.audit(folder,q,25000,read_only=True)
            self.assertEqual(stats['interrupts'][0],ROWS[q]['first'])
            for name in scan.clock.observations(folder):
                self.assertEqual(scan.digest(folder/name),ROWS[q]['sha256'][name])
        streams = clock_diff.compare(left,right)['streams']
        self.assertEqual(streams['GP0 transfers']['prefix'],22)
        self.assertEqual(streams['IRQ entries']['prefix'],0)
        for name in ('uart.log','bus.log'):
            self.assertEqual((left/name).read_bytes(),(right/name).read_bytes())


if __name__ == '__main__':
    unittest.main()
