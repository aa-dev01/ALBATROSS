"""Independent turn timing, silence and paired SystemC replay checks."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from shaft import (END, LOSS, ROOT, STEP, WIDTH, audit, campaign, capture, coast_fixture,
                   observe, pulses, shaft_edges)

BUILD = Path(sys.argv.pop(1))
LIVE = '--systemc' in sys.argv
if LIVE:
    sys.argv.remove('--systemc')


class Shaft(unittest.TestCase):
    def test_reference(self):
        self.assertEqual(campaign(BUILD,LIVE),(ROOT/'docs/evidence/shaft.html').read_text())

    def test_phase_across_stop(self):
        # Two half-speed intervals enclose a pause. The first rise is delayed by
        # exactly the pause plus one step, retaining the fractional turn.
        rows = [dict(rpm=0)]*12+[dict(rpm=5200)]*20
        self.assertEqual(next(shaft_edges(rows)),12*STEP+round(60e9/5200))
        self.assertEqual(list(shaft_edges(rows[:12])),[])
        for speed in (-1,18800,float('nan')):
            with self.assertRaises(ValueError):
                list(shaft_edges([dict(rpm=speed)]))

    def test_silence(self):
        stopped,turning = [list(shaft_edges(coast_fixture(loss))) for loss in (False,True)]
        self.assertEqual(len(stopped),124)
        self.assertEqual(stopped[-1],1554087912)
        self.assertEqual(stopped,[t for t in turning if t<LOSS])
        self.assertEqual(turning[124],1643076923)
        self.assertEqual(len(turning)-len(stopped),73)

    def test_cut(self):
        rows = capture(BUILD/'dynamics/tern-bench','cut')[1]
        self.assertEqual(rows[247]['shaft_w'],0)
        self.assertAlmostEqual(rows[247]['rpm'],5196.345389,places=5)
        turns = list(shaft_edges(rows))
        window = [t for t in turns if 1230000000<t<1280000000]
        self.assertEqual(window,[1235548762,1247103289,1258719124,1270396196])
        a,b,c,d = window
        self.assertEqual([round(60e9/p) for p in (c-b,c-a,d-c)],[5165,2590,5138])
        recorded = list(pulses([a,c,d]))
        self.assertEqual(audit(recorded,window,b),[a,c,d])
        with self.assertRaises(ValueError):
            audit(recorded,window)

    def test_window(self):
        bench = BUILD/'board/signal-bench' if LIVE else None
        rises = [STEP-WIDTH,2*STEP,END-1,END]
        tape = list(pulses(rises))
        self.assertEqual(tape,[(STEP-WIDTH,1,1),(STEP,1,0),(2*STEP,1,1),
                               (2*STEP+WIDTH,1,0),(END-1,1,1)])
        self.assertEqual(audit(observe(tape,bench)[0],rises),rises[:-1])
        for bad in [tape[1:],tape[:1]+tape[2:],tape[:1]+[(STEP-1,1,0)]+tape[2:],tape[:1]]:
            with self.assertRaises(ValueError):
                audit(bad,rises)


if __name__=='__main__':
    unittest.main()
