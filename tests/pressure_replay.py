"""Audit retained or live SystemC pressure captures against fresh Tern conversions."""
from copy import deepcopy
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from pressure import ROOT, MODES, audit, campaign, sources, verify

BUILD = Path(sys.argv.pop(1))
EXE = BUILD/'dynamics/tern-bench'
REPORT = ROOT/'docs/evidence/pressure.html'


class Replay(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.conversions = sources(EXE)
        cls.data = verify(EXE,REPORT)

    def test_outcomes(self):
        for mode,run in self.data.items():
            reads = run['reads']
            failed = [(i+1,r['error']) for i,r in enumerate(reads) if r['error']]
            expected = {'held':[(5,3),(6,3),(7,3)],'silent':[(5,1)]}
            self.assertEqual(failed,expected.get(mode,[]))
            self.assertTrue(all(not r['rx'] for r in reads if r['error']))
            self.assertEqual([v for _,v in reads[7]['rx']],[1,5,238,254])
            self.assertEqual([v for _,v in reads[8]['rx']],[1,4,2])
            self.assertEqual(reads[10]['rx'][-1],[32021720,254])
            self.assertEqual([v for _,v in reads[11]['rx']],[1,5,239,0])
        self.assertEqual(self.data['stretch']['reads'][4]['end']-
                         self.data['clean']['reads'][4]['end'],13620)

    def test_reject_corruption(self):
        for mode in MODES:
            original = self.data[mode]['events']
            for key in ('read','op','axi','rx','status','error','count','end','pitot','static','wire'):
                rows = deepcopy(original)
                row = next(r for r in rows if r[1]==key)
                row[2] ^= 1
                with self.assertRaises(ValueError,msg=key):
                    audit(mode,rows,self.conversions)
            for rows in [original[:-1],original+[original[-1]]]:
                with self.assertRaises(ValueError):
                    audit(mode,rows,self.conversions)
        held = deepcopy(self.data['held']['events'])
        next(r for r in held if r[0]==12605130)[0] += 10
        with self.assertRaises(ValueError):
            audit('held',held,self.conversions)

    def test_reject_mixed_data(self):
        # Even if the pins, AXI and host agree, substituting the next low
        # byte would combine two different pitot conversions.
        rows = deepcopy(self.data['clean']['events'])
        start = next(i for i,r in enumerate(rows) if r==[1999500,'op',5])
        stop = next(i for i,r in enumerate(rows) if r==[2022110,'rx',255])
        later = next(i for i,r in enumerate(rows) if r==[13519500,'op',5])
        end = next(i for i,r in enumerate(rows) if r==[13542110,'rx',2])
        rows[start:stop+1] = [[t-11520000,k,v] for t,k,v in rows[later:end+1]]
        rows.append([2000000,'pitot',1026])
        rows.sort(key=lambda r:r[0])
        with self.assertRaisesRegex(ValueError,'serial byte'):
            audit('clean',rows,self.conversions)


def live(lab):
    cmd = [BUILD/'board/pressure-bench',lab/'vzlab_i2c_native.so',BUILD/'board/libtern-pressure.so','clean']
    for payload in [b'',b'0 0 0 0 0\n',b'32768 0 0 0 0 0\n',b'0 -1 0 0 0 0\n',
                    b'0 0 0 0 0 1048576\n',b'0 0 0 0 0 0 extra\n',b'0 0 0 0 0 0\n1\n']:
        proc = subprocess.run(cmd,input=payload,capture_output=True,timeout=10)
        if proc.returncode!=1 or proc.stdout:
            raise ValueError('Malformed input reached simulation')
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)/'study'
        campaign(BUILD,lab,out)
        actual = verify(EXE,out/'pressure.html')
        if actual!=verify(EXE,REPORT):
            raise ValueError('Live timing differs from retained pressure study')


if __name__=='__main__':
    if len(sys.argv)==2:
        live(Path(sys.argv[1]))
    else:
        unittest.main()
