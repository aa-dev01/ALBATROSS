"""Portable checks and a separate live short campaign for the SPI stream."""
from dataclasses import replace
from pathlib import Path
import json
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from imu_stream import ROOT, Effects, campaign, capture, verify


class Stream(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.exe = Path(sys.argv[1])/'dynamics/tern-bench'
        cls.raw,cls.rows = capture(cls.exe)

    def test_world_handshake(self):
        def start(text):
            return subprocess.run([self.exe,'roll','--step-sources'],input=text,capture_output=True,timeout=10)
        pair = start(b'STEP 1\nSTEP 2\nSTOP\n')
        self.assertEqual(pair.returncode,0)
        self.assertEqual(pair.stdout,b''.join(self.raw.splitlines(keepends=True)[:3]))
        for req in [b'STEP 2\n',b'STEP 1\nSTEP 1\n',b'STEP 1\n',b'STEP 1 extra\n']:
            self.assertNotEqual(start(req).returncode,0)

    def test_effects(self):
        base = Effects()
        noise = replace(base,noise=True)
        a = [noise.convert(r) for r in self.rows]
        self.assertEqual(a,[noise.convert(r) for r in self.rows])
        self.assertNotEqual(a,[replace(noise,seed=1).convert(r) for r in self.rows])
        self.assertEqual(a[206],replace(noise,miss=206).convert(self.rows[206]))
        drift = replace(noise,drift=True)
        for actual,r in zip(a,self.rows,strict=True):
            clean = base.convert(r)
            self.assertTrue(all(abs(x-y)<=2 for x,y in zip(actual,clean,strict=True)))
            self.assertEqual(actual[1:],drift.convert(r)[1:])
        self.assertEqual(drift.convert(self.rows[-1])[0]-a[-1][0],32)

    def test_report(self):
        html = (ROOT/'docs/evidence/stream.html').read_text()
        data = json.JSONDecoder().raw_decode(html.split('const data=',1)[1])[0]
        self.assertEqual(data['changed'],207)
        self.assertEqual(data['words'],[[0]*7]+[[3,*Effects().convert(r)] for r in self.rows[:-1]])
        self.assertEqual(data['replacement'],[1,*data['words'][205][1:]])
        self.assertLess(data['replacement'][1],0)
        self.assertGreater(data['words'][206][1],0)


def live(build,lab):
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)/'short'
        campaign(build,lab,out,short=True)
        campaign(build,lab,out,short=True,replay=True)
        # Exact boundary, pin, SPI_RX, ready and terminal events are required.
        wire = (out/'clean-a/events.log').read_text().splitlines()
        codes = Effects().convert(capture(build/'dynamics/tern-bench')[1][0])
        line = wire[1]
        for old,new in [('2 ','4 '),('15000000000','15000000001'),('sample,2','sample,3'),
                        ('rx_response,3','rx_response,1'),('drdy,0','drdy,1'),
                        ('ready_after,0;','')]:
            if old not in line:
                raise ValueError(f'No event for {old}')
            try:
                verify(line.replace(old,new,1),2,210,codes,None)
            except ValueError:
                continue
            raise ValueError(f'Accepted mutated event {old}')
        cmd = [build/'board/imu-bench',lab/'vzlab_spi_native.so',build/'board/libtern-imu.so','park','2']
        for msg in (b'1EMPTY\n2 EMPTY\n',b'2 EMPTY\n',b'1 EMPTY\n1 EMPTY\n',b'1 EMPTY\n',b'1 IMU 1 2 3\n',b'1 IMU 1+2 3 4 5 6\n',
                    b'1 IMU 0 0 0 0 0 32768\n',b'1 IMU 1 2 3 4 5 6 7\n'):
            result = subprocess.run(cmd,input=msg,capture_output=True,timeout=10)
            count = 2 if msg.startswith(b'1 EMPTY\n') else 1
            if (result.returncode!=1 or not result.stdout.startswith(b'READY 5000000000\n')
                    or len(result.stdout.splitlines())!=count):
                raise ValueError(f'Bad protocol rejection for {msg!r}')


if __name__=='__main__':
    if len(sys.argv)==3:
        live(Path(sys.argv[1]),Path(sys.argv[2]))
    else:
        unittest.main(argv=sys.argv[:1])
