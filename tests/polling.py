"""Offline cross-checks for the saved polling trials, cost bins and measured edges."""
import hashlib
import json
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from tools import polling, poll_scope as scope, rtl_study

EVIDENCE = ROOT/'docs/evidence'
PROFILE = json.loads((EVIDENCE/'poll-profile.json').read_text())
RUNS = json.loads((EVIDENCE/'polling.json').read_text())


class Polling(unittest.TestCase):
    def test_runs(self):
        self.assertEqual(hashlib.sha256((EVIDENCE/'polling.json').read_bytes()).hexdigest(),
                         PROFILE['reference_sha256'])
        for trial, order in polling.schedule():
            self.assertEqual(list(RUNS['cases'][trial]), list(order))
            for case in RUNS['cases'][trial].values():
                self.assertEqual(case['transactions'],666656)
                self.assertEqual(case['insns']+case['wait_ns'],20_000_000)
                marks = case['releases_ns']
                self.assertEqual(len(marks),4)
                self.assertEqual(max(b-a for a,b in zip(marks,marks[1:])),case['p99_ns'])
        self.assertEqual(scope.report(PROFILE,RUNS),(EVIDENCE/'poll-scope.html').read_text())

    def test_active_rtl_study(self):
        study = json.loads((EVIDENCE/'rtl-study.json').read_text())
        previous = json.loads((EVIDENCE/'lockstep-cloud.json').read_text())
        self.assertEqual(study['observations']['poll'], RUNS['observations'])
        self.assertEqual(study['interval_sha256'], previous['sha256']['interval-1.dtb'])
        for label in ('microscope', 'sleep'):
            workload = previous['workloads'][label]
            self.assertEqual(study['interrupts'][label], workload['stats']['interrupts'])
            case = workload['cases']['stepped']
            expected = {k:v for k,v in case['sha256'].items()
                        if k.startswith('bus.log') or k in ('irq.txt','uart.log')}
            if label == 'sleep':
                expected['world.alb'] = case['tape_sha256']
            self.assertEqual(study['observations'][label], expected)
        for trial, paths in rtl_study.schedule():
            self.assertEqual(tuple(study['cases'][trial]), paths)
            for case in study['cases'][trial].values():
                for key in ('transactions', 'insns', 'wait_ns'):
                    self.assertEqual(case[key], study['reference'][key])
                marks = case['releases_ns']
                self.assertEqual(len(marks), 4)
                self.assertEqual(max(b-a for a,b in zip(marks,marks[1:])), case['p99_ns'])
        for profile in study['profiles'].values():
            self.assertEqual(profile['bins']['model']['calls'], 5_999_960)
            self.assertEqual(sum(v['ns'] for v in profile['bins'].values()), profile['total_ns'])

    def test_timer_accounting(self):
        for case in PROFILE['profiles'].values():
            rows = [f"COST total_ns={case['total_ns']}"]
            rows += [f"COST {k} calls={v['calls']} ns={v['ns']}" for k,v in case['bins'].items()]
            def audit():
                return scope.breakdown(rows,case['transactions'],case['host_ns'])
            self.assertEqual(audit()['bins'],case['bins'])
            rows[0] = f"COST total_ns={case['total_ns']+1}"
            self.assertRaises(ValueError,audit)
            rows.pop()
            self.assertRaises(ValueError,audit)

    def test_read_across_hold(self):
        rows = [f'EDGE ns={ns} ar={ar} r={r} aw={aw} w={w} b={b}'
                for win in PROFILE['windows'] for ns,ar,r,aw,w,b in win['edges']]
        points = scope.pin_edges(rows)
        self.assertEqual(points[9_999_990][:2],(333321,333321))
        self.assertEqual(points[10_000_000][:2],(333322,333321))
        self.assertEqual(points[10_000_010][:2],(333322,333322))
        self.assertRaises(ValueError,scope.pin_edges,rows[1:])
        self.assertRaises(ValueError,scope.pin_edges,rows+[rows[-1]])
        event = PROFILE['windows'][1]
        self.assertEqual(event['frame']['tick'],2)
        self.assertEqual(event['ns']-event['start'],7)
        self.assertEqual(event['end']-event['ns'],10)


if __name__ == '__main__':
    unittest.main()
