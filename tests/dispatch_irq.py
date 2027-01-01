"""Mutation checks for a locally captured IRQ study. Never edit the original."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

TOOL = Path(__file__).resolve().parents[1]/'tools/dispatch.py'


def verify(root, expected, short=True):
    command = [sys.executable,TOOL,'--verify',root]
    if short:
        command.append('--irq-only')
    result = subprocess.run(command,capture_output=True,text=True)
    if expected is None:
        if result.returncode:
            raise RuntimeError(result.stderr)
    elif not result.returncode or expected not in result.stderr:
        raise AssertionError(f'Expected rejection containing {expected!r}, got {result.stderr!r}')


def exercise(root):
    verify(root,None)
    verify(root,'Verification mode differs',short=False)
    # Copy all files, avoiding hard links back to the original evidence.
    with tempfile.TemporaryDirectory(prefix='dispatch-check-') as name:
        copy = Path(name)/'copy'
        shutil.copytree(root,copy)
        for filename,reason in (
            ('microscope/cache/irq.txt','IRQ evidence changed'),
            ('sleep/packet/uart.log','uart.log'),
            ('sleep/buffer/world.alb','World changed'),
            ('microscope/control/bus.log.clock','bus.log.clock'),
            ('sleep/profile/qemu.log','dispatch measurements'),
        ):
            target = copy/filename
            original = target.read_bytes()
            if filename.endswith('qemu.log'):
                target.write_bytes(original.replace(b'DISPATCH total',b'ABSENT total',1))
            else:
                target.write_bytes(original[:-1])
            verify(copy,reason)
            target.write_bytes(original)
            print(f'Rejected changed {filename}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture',type=Path)
    exercise(parser.parse_args().capture)
