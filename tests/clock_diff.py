"""Read-only comparisons against archived captures and independent mutations."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools.clock_diff import ARCHIVE, compare


class ClockDiff(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.source = ARCHIVE / 'reference-10ns'
        self.copy = shutil.copytree(self.source, Path(tmp.name) / 'capture')

    def replace(self, name, old, new):
        path = self.copy / name
        raw = path.read_bytes()
        self.assertIn(old, raw)
        path.write_bytes(raw.replace(old, new, 1))

    def cli(self, exit_code, *args):
        run = subprocess.run([sys.executable, ROOT / 'tools/clock_diff.py', *args],
                             capture_output=True, text=True, cwd=self.copy.parent)
        self.assertEqual(run.returncode, exit_code, run.stderr)
        return run.stdout

    def test_archived_order_and_consequence(self):
        text = self.cli(1)
        for token in ('read #23', '0x201', '0x265', '+100 counter ticks'):
            self.assertIn(token, text)
        streams = json.loads(self.cli(1, '--json'))['streams']
        qemu = streams['qemu.log']
        self.assertEqual(qemu['prefix'], 10)
        self.assertEqual(qemu['sync'], 'ALB ACK id=61 ns=5496 peer=5496\n')
        self.assertTrue(qemu['left'].startswith('VZLAB_IRQ_RECEIPT qemu_ns=5496'))
        self.assertEqual(qemu['right'], 'ALB SYNC id=62 ns=6496\n')
        self.assertIn('qemu_ns=6496', streams['IRQ receipts']['right'])
        self.assertIn('interrupted_pc=1002f4', streams['IRQ entries']['left'])
        self.assertIn('interrupted_pc=1002f0', streams['IRQ entries']['right'])
        bus = streams['bus.log']
        self.assertEqual(bus['prefix'], 26)
        self.assertIn('IRQ ps=4940000', bus['last'])
        self.assertIsNone(bus['sync'])
        self.assertIn('ps=5520000 n=23 op=R addr=43c00024 data=201', bus['left'])
        self.assertIn('ps=6520000 n=23 op=R addr=43c00024 data=265', bus['right'])
        self.assertEqual(streams['uart.log']['prefix'], 1)
        for name in ('irq.txt', 'bus.log.clock', 'worker.log'):
            self.assertEqual(streams[name]['missing'], ['left', 'right'])

    def test_idle_order(self):
        event = compare(ARCHIVE / 'commit-first', ARCHIVE / 'warp-first')['streams']['qemu.log']
        self.assertIn('ALB COMMIT insns=10014', event['left'])
        self.assertIn('ALB WARP insns=10002', event['right'])
        self.assertIn('ACK id=62', event['sync'])

    def test_disconnect_is_separate_from_guest_execution(self):
        streams = compare(ARCHIVE / 'commit-first', ARCHIVE / 'late-irq')['streams']
        for name in ('qemu.log', 'bus.log', 'uart.log'):
            self.assertEqual(streams[name]['status'], 'match')
        stop = streams['Shutdown clock']
        self.assertIn('142051 ns', stop['left'])
        self.assertIn('210051 ns', stop['right'])

    def test_direct_and_systemc_clock_names(self):
        self.replace('qemu.log', b'Disconnected clk=', b'Completed direct diagnostic clk=')
        self.replace('worker.log', b'systemc_ps=', b'rtl_ps=')
        report = compare(self.source, self.copy)
        self.assertEqual(report['result'], 'recorded streams match')
        self.assertEqual(report['streams']['Shutdown clock']['prefix'], 1)
        self.replace('qemu.log', b'clk=25000 ns', b'clk=25001 ns')
        self.assertEqual(compare(self.source, self.copy)['streams']['Shutdown clock']['status'], 'changed')

    def test_identical_and_wall_time_only(self):
        baseline = self.cli(0, self.source, self.copy)
        self.replace('worker.log', b'wall_ns=44184805', b'wall_ns=7')
        self.assertEqual(self.cli(0, self.source, self.copy), baseline)
        self.replace('qemu.log', b'/tmp/alc-dzzf1p3y', b'/tmp/different-socket')
        self.assertEqual(self.cli(0, self.source, self.copy), baseline)

    def test_corrupted_transfer(self):
        self.replace('bus.log', b'data=1cb ', b'data=1cc ')
        bus = compare(self.source, self.copy)['streams']['bus.log']
        self.assertEqual(bus['prefix'], 26)
        self.assertEqual(bus['sync'], 'SYNC 4960 4960000\n')
        self.assertIn('data=1cc', bus['right'])

    def test_deleted_sync_keeps_transfer_evidence(self):
        self.replace('bus.log.clock', b'SYNC 20 20000\n', b'')
        streams = compare(self.source, self.copy)['streams']
        diff = streams['bus.log.clock']
        self.assertEqual(diff['sync'], 'SYNC 10 10000\n')
        self.assertEqual(diff['left'], 'SYNC 20 20000\n')
        self.assertEqual(diff['right'], 'SYNC 30 30000\n')
        self.assertEqual(streams['GP0 transfers'], dict(status='match', prefix=184))

    def test_removed_tail_and_missing_file_are_distinct(self):
        self.replace('bus.log.clock', b'SYNC 25000 25000000\n', b'')
        event = compare(self.source, self.copy)['streams']['bus.log.clock']
        self.assertIsNone(event['right'])
        self.assertEqual(event['sync'], 'SYNC 24990 24990000\n')
        (self.copy / 'bus.log.clock').unlink()
        report = json.loads(self.cli(2, '--json', self.source, self.copy))
        self.assertEqual(report['result'], 'inconclusive')
        self.assertEqual(report['streams']['bus.log.clock']['missing'], ['right'])

    def test_changed_stop_and_changed_pc_are_observable(self):
        self.replace('worker.log', b'wait_ns=3802', b'wait_ns=3803')
        self.replace('qemu.log', b'interrupted_pc=1002fc', b'interrupted_pc=100300')
        streams = compare(self.source, self.copy)['streams']
        self.assertEqual(streams['worker.log']['status'], 'changed')
        self.assertEqual(streams['IRQ entries']['prefix'], 0)
        self.assertEqual(streams['irq.txt']['status'], 'match')
        self.assertNotEqual((self.copy / 'qemu.log').read_bytes(), (self.source / 'qemu.log').read_bytes())

    def test_extra_probes_and_different_schedule(self):
        report = compare(self.source, ARCHIVE / 'aligned')
        self.assertEqual(report['probes'], [False, True])
        streams = report['streams']
        for name in ('qemu.log', 'bus.log', 'GP0 transfers', 'irq.txt', 'uart.log'):
            self.assertEqual(streams[name]['status'], 'match')
        self.assertEqual(streams['bus.log.clock']['prefix'], 0)

    def test_segment_and_world_changes(self):
        other = shutil.copytree(self.source, self.copy.parent / 'other')
        for folder in (self.copy, other):
            (folder / 'bus.log.12000').write_bytes(b'IRQ ps=1000 level=1 rtl_ticks=1\n')
            (folder / 'world.alb').write_bytes(b'header\nrow\n')
        self.replace('bus.log.12000', b'level=1', b'level=0')
        self.replace('world.alb', b'row\n', b'row')
        streams = compare(other, self.copy)['streams']
        self.assertEqual(streams['bus.log']['prefix'], 193)
        self.assertEqual(streams['world.alb']['prefix'], 1)

    def test_empty_directories_are_not_a_match(self):
        empty = self.copy.parent / 'empty'
        empty.mkdir()
        self.assertIn('inconclusive', self.cli(2, empty, empty))


if __name__ == '__main__':
    unittest.main()
