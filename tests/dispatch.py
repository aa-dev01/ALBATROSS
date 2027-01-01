"""Offline checks for the pinned QEMU trials and the exclusive CPU/wall ledger."""
import json
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools import dispatch

EVIDENCE = ROOT/'docs/evidence'
RUN = json.loads((EVIDENCE/'dispatch.json').read_text())
PREVIOUS = json.loads((EVIDENCE/'rtl-study.json').read_text())
CONTROLS = json.loads((EVIDENCE/'lockstep-cloud.json').read_text())['workloads']


def rows(p):
    return [f"DISPATCH total wall={p['wall_ns']} cpu={p['cpu_ns']}",
            f"DISPATCH tcg_returns={p['tcg_returns']}"] + [
        f"DISPATCH {name} calls={v['calls']} wall={v['wall_ns']} cpu={v['cpu_ns']}"
        for name,v in p['bins'].items()]


def stats(label):
    work = CONTROLS[label]
    return dict(transactions=work['stats']['transactions'], syncs=work['cases']['stepped']['syncs'])


class Dispatch(unittest.TestCase):
    def test_control(self):
        self.assertEqual(RUN['observations'], PREVIOUS['observations'])
        self.assertEqual(RUN['source_sha256'], PREVIOUS['source_sha256'])
        self.assertEqual(RUN['dtb_sha256'], PREVIOUS['interval_sha256'])
        hashes = RUN['sha256']
        for k in ('qemu-direct','libclock-direct.so','vzlab_arm_native.so','blink.elf','firmware.elf'):
            self.assertEqual(hashes[k], PREVIOUS['sha256'][k])
        self.assertEqual(hashes['qemu-direct'], hashes['qemu-control'])
        self.assertEqual(len({hashes['qemu-'+k] for k in ('control','packet','cache','profile')}),4)
        self.assertNotEqual(hashes['libclock-direct-buffer.so'], hashes['libclock-direct.so'])
        for name in dispatch.CHANGES:
            variant = dispatch.options(name)
            base = dispatch.options('control')
            self.assertEqual(sum(v != base[k] for k,v in variant.items()),1)
            self.assertNotIn('profile', variant['emulator'].name)
            self.assertNotIn('profile', variant['direct'].name)

    def test_irq_only_inputs(self):
        obs = {k:RUN['observations'][k] for k in ('microscope','sleep')}
        hashes = RUN['sha256']
        source,dtb = RUN['source_sha256'],RUN['dtb_sha256']
        dispatch.check_irq_inputs(obs,hashes,source,dtb)
        for altered in (RUN['observations'], {'sleep':obs['sleep']},
                        dict(obs, microscope=obs['sleep'])):
            self.assertRaises(ValueError, dispatch.check_irq_inputs, altered,hashes,source,dtb)
        for key in ('firmware.elf','qemu-direct'):
            changed = dict(hashes)
            changed[key] = '0'*64
            self.assertRaises(ValueError, dispatch.check_irq_inputs, obs,changed,source,dtb)
        self.assertRaises(ValueError, dispatch.check_irq_inputs, obs,hashes,source,'')
        self.assertRaises(ValueError, dispatch.check_irq_inputs, obs,hashes,'',dtb)

    def check_case(self, case, label, name):
        self.assertGreaterEqual(case['threads'],2)
        self.assertGreater(case['user_us'],0)
        self.assertGreaterEqual(case['system_us'],0)
        if label != 'microscope':
            marks = case['releases_ns']
            self.assertEqual(len(marks),4)
            self.assertTrue(all(a < b for a,b in zip([0]+marks, marks+[case['host_ns']])))
            self.assertEqual(case['p99_ns'],max(b-a for a,b in zip(marks,marks[1:])))
        self.assertEqual(name == 'profile', 'profile' in case)
        if name == 'profile':
            p = case['profile']
            self.assertEqual(dispatch.profile(rows(p),stats(label)),p)
            self.assertLessEqual(p['wall_ns'],case['host_ns'])

    def test_cases(self):
        for label in ('microscope','sleep'):
            self.assertEqual(set(RUN['irq'][label]),{'control','profile','cache','packet','buffer'})
            for name, case in RUN['irq'][label].items():
                self.check_case(case,label,name)
        expected = []
        for mode, pairs in (('idle',6),('loaded',4)):
            for change in dispatch.CHANGES:
                for i in range(1,pairs+1):
                    pair = RUN['cases'][f'{mode}-{change}-{i}']
                    self.assertEqual(list(pair), ['control',change] if i%2 else [change,'control'])
            for trial, order in dispatch.schedule(mode == 'loaded'):
                key = mode+'-'+trial
                expected.append(key)
                dispatch.check_load(RUN['load'][key], RUN['cpu'], RUN['cpus'], mode == 'loaded')
                self.assertEqual(tuple(RUN['cases'][key]), order)
                for name in order:
                    self.check_case(RUN['cases'][key][name], 'poll', name)
        self.assertEqual(list(RUN['cases']), expected)
        self.assertEqual(list(RUN['load']), expected)

    def test_reject_incomplete_or_double_counted_time(self):
        p = RUN['cases']['idle-profile-1']['profile']['profile']
        original = rows(p)
        for key in ('cpu_ns','wall_ns'):
            broken = rows(dict(p, **{key:p[key]+1}))
            self.assertRaises(ValueError, dispatch.profile, broken, stats('poll'))
        self.assertRaises(ValueError, dispatch.profile, original[:-1], stats('poll'))
        self.assertRaises(ValueError, dispatch.profile, original+[original[-1]], stats('poll'))
        self.assertRaises(ValueError, dispatch.profile, original, stats('sleep'))
        self.assertRaises(ValueError, dispatch.profile, rows(dict(p,tcg_returns=0)), stats('poll'))

    def test_reject_absent_contention(self):
        load = RUN['load']['loaded-packet-1']
        for bad in (dict(load,worker_cpus=[]), dict(load,worker_cpu_seconds=[0]*load['load_workers'])):
            self.assertRaises(ValueError, dispatch.check_load, bad, RUN['cpu'], RUN['cpus'], True)


if __name__ == '__main__':
    unittest.main()
