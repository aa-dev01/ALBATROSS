"""Unit tests for the scorer. Never substitute fixture rows for a live run."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import level0


class Gate(unittest.TestCase):
    def test_scoring(self):
        slow = dict(completed=12000, error=None, pl_elapsed_ps=60*10**12, qemu_disconnect_ns=60052,
                    wall_ns=987*10**9, observed_p99_ns=100*10**6, speed_x=.06,
                    speed_target_met=False, p99_target_met=False,
                    load=dict(worker_cpu_seconds=[6.5]))
        trace = b'hello\n'+b'x\n'*12000
        traces = [trace, trace]
        self.assertEqual(level0.verdict([slow, slow], traces), 'PASS')
        for change in (dict(completed=11999), dict(error='stale'), dict(pl_elapsed_ps=0),
                       dict(qemu_disconnect_ns=60053)):
            self.assertEqual(level0.verdict([slow, slow | change], traces), 'FAIL')
        for pair in ([trace, trace[:-2]+b'y\n'], [trace[:-2]]*2):
            self.assertEqual(level0.verdict([slow, slow], pair), 'FAIL')
        self.assertNotEqual(level0.verdict([slow, slow | dict(load=None)], traces), 'PASS')

    def test_echo(self):
        before = dict(time_ps=50000000, reads=0, writes=0, transactions=0)
        row = dict(op='tick', start_ps=50000000, time_ps=5050000000, gpio=968, reads=1, writes=1,
                   transactions=2, switches=200, buttons=3, sample_ps=50010000, sample=968,
                   change_ps=50040000, changes=[[50040000, 968]], wall_ns=1)
        level0.validate(row, before, 200, 3)
        for key, bad in dict(op='send', start_ps=50000001, time_ps=5050000001, gpio=200,
                             reads=2, writes=0, transactions=1, switches=201, buttons=0,
                             sample_ps=50040001, sample=0, change_ps=None, changes=row['changes']*2).items():
            with self.subTest(key=key), self.assertRaises(ValueError):
                level0.validate(row | {key: bad}, before, 200, 3)
        self.assertEqual(level0.canonical(row), level0.canonical(row | dict(wall_ns=10000)))
        self.assertNotEqual(level0.canonical(row), level0.canonical(row | dict(change_ps=50039999)))


if __name__ == '__main__':
    unittest.main()
