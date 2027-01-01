"""Independent turn timing, silence and paired SystemC replay checks."""
import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from shaft_phase import crossings, delay, partition, study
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

    def test_recorded_phase(self):
        results = study(BUILD)
        self.assertEqual(results,json.loads((ROOT/'docs/evidence/shaft-phase.json').read_text()))
        self.assertEqual(results['constant']['max_ns'],0)
        self.assertEqual(results['constant']['min_ns'],0)
        self.assertEqual(results['roll']['changed_rise_windows'],57)
        self.assertEqual(results['cut_before_limit']['changed_rise_windows'],2)
        self.assertEqual(results['cut_before_limit']['matched'],159)

    def test_stop_and_loss_with_preceding_speed(self):
        stop,loss = (coast_fixture(flag) for flag in (False,True))
        reference,total = crossings(stop,False)
        held,starting = crossings(stop,True)
        turning,_ = crossings(loss,True)
        self.assertEqual(total,1497600)
        self.assertEqual(starting-total,2600)
        self.assertEqual((len(reference),len(held)),(124,125))
        self.assertEqual(held[-1],1629871795)
        self.assertEqual(held[:-1],[t for t in turning if t<LOSS])
        self.assertGreater(held[-1],LOSS)
        # With starting speed held, an interval's final sample cannot
        # change any turn in that interval or the prefix before it.
        left,right = [dict(rpm=v) for v in (5200,0)]
        a,b = [left,left,left],[left,left,right]
        self.assertEqual(crossings(a,True),crossings(b,True))
        self.assertNotEqual(crossings(a,False),crossings(b,False))
        for bad in (-1,12000,float('nan')):
            with self.assertRaises(ValueError):
                crossings([dict(rpm=bad)],True)

    def test_delayed_recording(self):
        results = study(BUILD,delay)
        self.assertEqual(results,json.loads((ROOT/'docs/evidence/shaft-delay.json').read_text()))
        cut = results['cut_before_limit']
        self.assertEqual((cut['omitted_turn'],cut['retarget_turn']),(112,111))
        self.assertEqual(cut['retarget_ns'],1235548762+STEP)
        self.assertEqual(cut['omitted_ns'],1247103289+STEP)
        roll = results['roll']
        self.assertEqual((roll['visible'],roll['pending_rises'],roll['pending_falls']),(986,1,1))
        self.assertEqual(roll['next_ns'],10003350402)

    def test_delayed_boundaries(self):
        edge = END-STEP
        self.assertEqual(partition([edge-1,edge,edge+1], END),([END-1],[END,END+1]))
        self.assertEqual(partition([edge-WIDTH],END),([END-WIDTH],[]))
        self.assertEqual(partition([edge],END),([],[END]))
        # Delay the original visible histories, including falls and omission.
        for omit in (False,True):
            traces = []
            for loss in (False,True):
                rises = list(shaft_edges(coast_fixture(loss)))
                target = next(r for r in rises if r>=248*STEP)
                edges = [t for t,_,_ in pulses(rises) if (not loss or t<LOSS)
                         and not (omit and target<=t<=target+WIDTH)]
                traces.append(partition(edges,END))
            self.assertEqual(traces[0],traces[1])
            self.assertEqual(traces[0][0][-1],1559087912+WIDTH)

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
